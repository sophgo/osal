#include <rtthread.h>
#include <stdio.h>
#include <limits.h>
#include "osal.h"
#include "osal_inner.h"

typedef struct {
	rt_sem_t wake_sem;
	volatile rt_uint32_t waiters;
} osal_rtt_wait;

static int wait_condition(osal_wait_condition_func func, const void *param)
{
	return func == NULL || func(param);
}

static int wait_result(unsigned long ms, uint64_t deadline)
{
	uint64_t remaining;

	if (ms == OSAL_TIMEOUT_INFINITE) {
		return OSAL_SUCCESS;
	}

	remaining = deadline - rt_tick_get();
	if (remaining == 0) {
		return OSAL_WAIT_COMPLETE_MIN_REMAINING;
	}
	return remaining > INT_MAX ? INT_MAX : (int)remaining;
}

static int osal_rtt_ms_to_ticks(unsigned long ms, rt_tick_t *ticks)
{
	uint64_t value = ((uint64_t)ms * RT_TICK_PER_SECOND + 999ULL) / 1000ULL;

	if (value >= RT_TICK_MAX) {
		return OSAL_EOVERFLOW;
	}
	*ticks = (rt_tick_t)value;
	return OSAL_SUCCESS;
}

int osal_wait_init(osal_wait *wait)
{
	osal_rtt_wait *internal;
	static uint32_t index;
	char name[RT_NAME_MAX];

	if (wait == NULL || wait->wait != NULL) {
		osal_log("parameter invalid\n");
		return OSAL_EINVAL;
	}

	internal = rt_malloc(sizeof(*internal));
	if (internal == NULL) {
		return OSAL_ENOMEM;
	}

	(void)snprintf(name, sizeof(name), "osal_wait_%u", index++);
	internal->wake_sem = rt_sem_create(name, 0, RT_IPC_FLAG_FIFO);
	internal->waiters = 0;
	if (internal->wake_sem == NULL) {
		rt_free(internal);
		return OSAL_ENOMEM;
	}

	wait->wait = internal;
	return OSAL_SUCCESS;
}

static int osal_wait_common(osal_wait *wait, osal_wait_condition_func func,
			    const void *param, unsigned long ms,
			    rt_bool_t interruptible)
{
	osal_rtt_wait *internal;
	uint64_t deadline = 0;
	rt_base_t level;
	rt_int32_t wait_time;
	rt_err_t ret;
	rt_tick_t timeout_ticks;

	if (wait == NULL || wait->wait == NULL) {
		osal_log("parameter invalid\n");
		return OSAL_EINVAL;
	}

	internal = wait->wait;
	if (ms != OSAL_TIMEOUT_INFINITE) {
		if (osal_rtt_ms_to_ticks(ms, &timeout_ticks) != OSAL_SUCCESS) {
			return OSAL_EOVERFLOW;
		}
		deadline = (uint64_t)rt_tick_get() + timeout_ticks;
	}

	for (;;) {
		/* Register before testing the condition so a concurrent wakeup
		 * cannot be lost between the condition check and sleep. */
		level = rt_hw_interrupt_disable();
		internal->waiters++;
		rt_hw_interrupt_enable(level);

		if (wait_condition(func, param)) {
			level = rt_hw_interrupt_disable();
			internal->waiters--;
			rt_hw_interrupt_enable(level);
			return wait_result(ms, deadline);
		}

		if (ms != OSAL_TIMEOUT_INFINITE) {
			uint64_t remaining = deadline - (uint64_t)rt_tick_get();

			if (remaining == 0) {
				level = rt_hw_interrupt_disable();
				internal->waiters--;
				rt_hw_interrupt_enable(level);
				return 0;
			}
			wait_time = remaining > INT_MAX ? INT_MAX :
				(rt_int32_t)remaining;
		} else {
			wait_time = RT_WAITING_FOREVER;
		}

		ret = interruptible ?
			rt_sem_take_interruptible(internal->wake_sem, wait_time) :
			rt_sem_take(internal->wake_sem, wait_time);

		level = rt_hw_interrupt_disable();
		internal->waiters--;
		rt_hw_interrupt_enable(level);

		if (interruptible && ret != RT_EOK && ret != -RT_ETIMEOUT) {
			return OSAL_ERESTARTSYS;
		}
		if (ret != RT_EOK) {
			return 0;
		}
	}
}

int osal_wait_interruptible(osal_wait *wait, osal_wait_condition_func func,
			    const void *param)
{
	return osal_wait_common(wait, func, param, OSAL_TIMEOUT_INFINITE,
				RT_TRUE);
}

int osal_wait_uninterruptible(osal_wait *wait, osal_wait_condition_func func,
			      const void *param)
{
	return osal_wait_common(wait, func, param, OSAL_TIMEOUT_INFINITE,
				RT_FALSE);
}

int osal_wait_timeout_interruptible(osal_wait *wait,
				    osal_wait_condition_func func,
				    const void *param, unsigned long ms)
{
	return osal_wait_common(wait, func, param, ms, RT_TRUE);
}

int osal_wait_timeout_uninterruptible(osal_wait *wait,
				      osal_wait_condition_func func,
				      const void *param, unsigned long ms)
{
	return osal_wait_common(wait, func, param, ms, RT_FALSE);
}

static void osal_wait_wakeup_common(osal_wait *wait)
{
	osal_rtt_wait *internal;
	rt_base_t level;
	rt_uint32_t wakeups;

	if (wait == NULL || wait->wait == NULL) {
		osal_log("wait is NULL\n");
		return;
	}

	internal = wait->wait;
	level = rt_hw_interrupt_disable();
	wakeups = internal->waiters ? internal->waiters : 1;
	rt_hw_interrupt_enable(level);

	while (wakeups-- > 0) {
		rt_sem_release(internal->wake_sem);
	}
}

void osal_wait_wakeup(osal_wait *wait)
{
	osal_wait_wakeup_common(wait);
}

void osal_wait_wakeup_interruptible(osal_wait *wait)
{
	osal_wait_wakeup_common(wait);
}

void osal_wait_destroy(osal_wait *wait)
{
	osal_rtt_wait *internal;

	if (wait == NULL || wait->wait == NULL) {
		osal_log("wait is NULL\n");
		return;
	}

	internal = wait->wait;
	rt_sem_delete(internal->wake_sem);
	rt_free(internal);
	wait->wait = NULL;
}
