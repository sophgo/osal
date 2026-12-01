#include <rtthread.h>
#include <stdio.h>
#include <limits.h>
#include "osal.h"
#include "osal_inner.h"

typedef struct {
	rt_mutex_t mutex;
	rt_sem_t sem;
	volatile rt_bool_t all_done;
	rt_uint32_t waiters;
} osal_rtt_completion;

static rt_err_t osal_rtt_sem_take_until(rt_sem_t sem, uint64_t deadline)
{
	for (;;) {
		uint64_t remaining = deadline - (uint64_t)rt_tick_get();
		rt_int32_t wait_time;
		rt_err_t ret;

		if (remaining == 0) {
			return -RT_ETIMEOUT;
		}

		wait_time = remaining > INT_MAX ? INT_MAX : (rt_int32_t)remaining;
		ret = rt_sem_take(sem, wait_time);
		if (ret != -RT_ETIMEOUT || remaining <= (uint64_t)wait_time) {
			return ret;
		}
	}
}

int osal_completion_init(osal_completion *com)
{
	osal_rtt_completion *internal;
	static rt_uint32_t index;
	char name[RT_NAME_MAX];
	char mutex_name[RT_NAME_MAX];

	if (com == NULL || com->completion != NULL) {
		osal_log("parameter invalid\n");
		return OSAL_EINVAL;
	}

	internal = rt_malloc(sizeof(*internal));
	if (internal == NULL) {
		return OSAL_ENOMEM;
	}
	rt_memset(internal, 0, sizeof(*internal));

	(void)snprintf(name, sizeof(name), "osal_cmpl_%u", index++);
	(void)snprintf(mutex_name, sizeof(mutex_name), "osal_cmplm_%u", index);
	internal->mutex = rt_mutex_create(mutex_name, RT_IPC_FLAG_PRIO);
	if (internal->mutex == NULL) {
		rt_free(internal);
		return OSAL_ENOMEM;
	}

	internal->sem = rt_sem_create(name, 0, RT_IPC_FLAG_FIFO);
	if (internal->sem == NULL) {
		rt_mutex_delete(internal->mutex);
		rt_free(internal);
		return OSAL_ENOMEM;
	}

	internal->all_done = RT_FALSE;
	internal->waiters = 0;
	com->completion = internal;
	return OSAL_SUCCESS;
}

void osal_completion_reinit(osal_completion *com)
{
	osal_rtt_completion *internal;

	if (com == NULL || com->completion == NULL) {
		osal_log("parameter invalid\n");
		return;
	}

	internal = com->completion;
	rt_mutex_take(internal->mutex, RT_WAITING_FOREVER);
	internal->all_done = RT_FALSE;
	while (rt_sem_trytake(internal->sem) == RT_EOK) {
	}
	rt_mutex_release(internal->mutex);
}

void osal_complete(osal_completion *com)
{
	osal_rtt_completion *internal;

	if (com == NULL || com->completion == NULL) {
		osal_log("parameter invalid\n");
		return;
	}

	internal = com->completion;
	rt_sem_release(internal->sem);
}

void osal_complete_all(osal_completion *com)
{
	osal_rtt_completion *internal;
	rt_uint32_t waiters;

	if (com == NULL || com->completion == NULL) {
		osal_log("parameter invalid\n");
		return;
	}

	internal = com->completion;
	rt_mutex_take(internal->mutex, RT_WAITING_FOREVER);
	waiters = internal->waiters;
	internal->all_done = RT_TRUE;
	rt_mutex_release(internal->mutex);

	while (waiters-- > 0) {
		rt_sem_release(internal->sem);
	}
}

void osal_wait_for_completion(osal_completion *com)
{
	osal_rtt_completion *internal;
	rt_bool_t wait = RT_FALSE;

	if (com == NULL || com->completion == NULL) {
		osal_log("parameter invalid\n");
		return;
	}

	internal = com->completion;
	rt_mutex_take(internal->mutex, RT_WAITING_FOREVER);
	if (!internal->all_done) {
		internal->waiters++;
		wait = RT_TRUE;
	}
	rt_mutex_release(internal->mutex);

	if (wait) {
		(void)rt_sem_take(internal->sem, RT_WAITING_FOREVER);
		rt_mutex_take(internal->mutex, RT_WAITING_FOREVER);
		internal->waiters--;
		rt_mutex_release(internal->mutex);
	}
}

unsigned long osal_wait_for_completion_timeout(osal_completion *com,
					       unsigned long timeout)
{
	osal_rtt_completion *internal;
	uint64_t deadline;
	rt_int32_t wait_time;
	rt_err_t ret = RT_EOK;
	rt_bool_t wait = RT_FALSE;
	unsigned long remaining;

	if (com == NULL || com->completion == NULL) {
		osal_log("parameter invalid\n");
		return 0;
	}

	internal = com->completion;
	if (timeout == OSAL_TIMEOUT_INFINITE) {
		wait_time = RT_WAITING_FOREVER;
	} else {
		deadline = (uint64_t)rt_tick_get() + timeout;
	}

	rt_mutex_take(internal->mutex, RT_WAITING_FOREVER);
	if (!internal->all_done) {
		internal->waiters++;
		wait = RT_TRUE;
	}
	rt_mutex_release(internal->mutex);

	if (wait) {
		ret = timeout == OSAL_TIMEOUT_INFINITE ?
			rt_sem_take(internal->sem, wait_time) :
			osal_rtt_sem_take_until(internal->sem, deadline);
		rt_mutex_take(internal->mutex, RT_WAITING_FOREVER);
		internal->waiters--;
		rt_mutex_release(internal->mutex);
	}

	if (ret != RT_EOK) {
		return 0;
	}
	if (timeout == OSAL_TIMEOUT_INFINITE) {
		return OSAL_TIMEOUT_INFINITE;
	}

	remaining = deadline - (uint64_t)rt_tick_get();
	return remaining ? remaining : OSAL_WAIT_COMPLETE_MIN_REMAINING;
}

void osal_complete_destory(osal_completion *com)
{
	osal_rtt_completion *internal;

	if (com == NULL || com->completion == NULL) {
		osal_log("parameter invalid\n");
		return;
	}

	internal = com->completion;
	rt_sem_delete(internal->sem);
	rt_mutex_delete(internal->mutex);
	rt_free(internal);
	com->completion = NULL;
}
