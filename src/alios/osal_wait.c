#include <errno.h>
#include <limits.h>
#include <stdlib.h>
#include <aos/kernel.h>
#include "osal.h"
#include "osal_inner.h"

typedef struct {
	aos_mutex_t mutex;
	aos_sem_t wake_sem;
	unsigned int waiters;
} osal_aos_wait;

static int wait_condition(osal_wait_condition_func func, const void *param)
{
	return func == NULL || func(param);
}

static uint64_t osal_aos_ms_to_ticks_ceil(uint64_t ms)
{
	const uint64_t hz = (uint64_t)aos_get_hz();

	return (ms * hz + 999ULL) / 1000ULL;
}

static uint64_t osal_aos_ticks_to_ms_ceil(uint64_t ticks)
{
	const uint64_t hz = (uint64_t)aos_get_hz();

	return (ticks * 1000ULL + hz - 1ULL) / hz;
}

static int osal_aos_sem_wait_ticks(aos_sem_t *sem, uint64_t timeout)
{
	const uint64_t max_wait_ms = AOS_WAIT_FOREVER - 1ULL;
	uint64_t deadline = (uint64_t)aos_sys_tick_get() + timeout;
	int ret;

	for (;;) {
		uint64_t remaining_ticks = deadline - (uint64_t)aos_sys_tick_get();
		uint64_t wait_ms;

		if (remaining_ticks == 0) {
			return OSAL_ETIMEDOUT;
		}

		wait_ms = osal_aos_ticks_to_ms_ceil(remaining_ticks);
		if (wait_ms > max_wait_ms) {
			wait_ms = max_wait_ms;
		}

		ret = aos_sem_wait(sem, (unsigned int)wait_ms);
		if (ret == 0 || ret != -ETIMEDOUT) {
			return ret;
		}
	}
}

static int wait_remaining_ticks(uint64_t deadline)
{
	uint64_t ticks = deadline - (uint64_t)aos_sys_tick_get();

	if (ticks == 0) {
		return OSAL_WAIT_COMPLETE_MIN_REMAINING;
	}

	return ticks > INT_MAX ? INT_MAX : (int)ticks;
}

int osal_wait_init(osal_wait *wait)
{
	osal_aos_wait *internal;

	if (wait == NULL || wait->wait != NULL) {
		osal_log("parameter invalid\n");
		return OSAL_EINVAL;
	}

	internal = malloc(sizeof(*internal));
	if (internal == NULL) {
		return OSAL_ENOMEM;
	}

	if (aos_mutex_new(&internal->mutex) != 0) {
		free(internal);
		return OSAL_ENOMEM;
	}
	if (aos_sem_new(&internal->wake_sem, 0) != 0) {
		aos_mutex_free(&internal->mutex);
		free(internal);
		return OSAL_ENOMEM;
	}
	internal->waiters = 0;
	wait->wait = internal;

	return OSAL_SUCCESS;
}

static int osal_wait_common(osal_wait *wait, osal_wait_condition_func func,
			    const void *param, unsigned long ms)
{
	osal_aos_wait *internal;
	uint64_t deadline;
	int ret;

	if (wait == NULL || wait->wait == NULL) {
		osal_log("parameter invalid\n");
		return OSAL_EINVAL;
	}

	internal = wait->wait;
	if (ms != OSAL_TIMEOUT_INFINITE) {
		deadline = (uint64_t)aos_sys_tick_get() +
			   osal_aos_ms_to_ticks_ceil(ms);
	}

	for (;;) {
		if (aos_mutex_lock(&internal->mutex, AOS_WAIT_FOREVER) != 0) {
			return OSAL_FAILURE;
		}
		if (wait_condition(func, param)) {
			aos_mutex_unlock(&internal->mutex);
			return ms == OSAL_TIMEOUT_INFINITE ?
				OSAL_SUCCESS : wait_remaining_ticks(deadline);
		}

		if (ms != OSAL_TIMEOUT_INFINITE &&
		    deadline <= (uint64_t)aos_sys_tick_get()) {
			aos_mutex_unlock(&internal->mutex);
			return 0;
		}

		internal->waiters++;
		aos_mutex_unlock(&internal->mutex);

		ret = ms == OSAL_TIMEOUT_INFINITE ?
			aos_sem_wait(&internal->wake_sem, AOS_WAIT_FOREVER) :
			osal_aos_sem_wait_ticks(&internal->wake_sem,
						deadline - aos_sys_tick_get());

		aos_mutex_lock(&internal->mutex, AOS_WAIT_FOREVER);
		internal->waiters--;
		aos_mutex_unlock(&internal->mutex);

		if (ret != 0) {
			return 0;
		}
	}
}

int osal_wait_interruptible(osal_wait *wait, osal_wait_condition_func func,
			    const void *param)
{
	return osal_wait_common(wait, func, param, OSAL_TIMEOUT_INFINITE);
}

int osal_wait_uninterruptible(osal_wait *wait, osal_wait_condition_func func,
			      const void *param)
{
	return osal_wait_common(wait, func, param, OSAL_TIMEOUT_INFINITE);
}

int osal_wait_timeout_interruptible(osal_wait *wait,
				    osal_wait_condition_func func,
				    const void *param, unsigned long ms)
{
	return osal_wait_common(wait, func, param, ms);
}

int osal_wait_timeout_uninterruptible(osal_wait *wait,
				      osal_wait_condition_func func,
				      const void *param, unsigned long ms)
{
	return osal_wait_common(wait, func, param, ms);
}

static void osal_wait_wakeup_common(osal_wait *wait)
{
	osal_aos_wait *internal;
	unsigned int wakeups;

	if (wait == NULL || wait->wait == NULL) {
		osal_log("wait is NULL\n");
		return;
	}

	internal = wait->wait;
	aos_mutex_lock(&internal->mutex, AOS_WAIT_FOREVER);
	wakeups = internal->waiters ? internal->waiters : 1;
	aos_mutex_unlock(&internal->mutex);

	while (wakeups-- > 0) {
		aos_sem_signal(&internal->wake_sem);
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
	osal_aos_wait *internal;

	if (wait == NULL || wait->wait == NULL) {
		osal_log("wait is NULL\n");
		return;
	}

	internal = wait->wait;
	aos_sem_free(&internal->wake_sem);
	aos_mutex_free(&internal->mutex);
	free(internal);
	wait->wait = NULL;
}
