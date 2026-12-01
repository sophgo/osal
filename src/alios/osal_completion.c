#include <errno.h>
#include <limits.h>
#include <stdlib.h>
#include <aos/kernel.h>
#include "osal.h"
#include "osal_inner.h"

typedef struct {
	aos_mutex_t mutex;
	aos_sem_t sem;
	unsigned int waiters;
	volatile unsigned char all_done;
} osal_aos_completion;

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

int osal_completion_init(osal_completion *com)
{
	osal_aos_completion *internal;

	if (com == NULL || com->completion != NULL) {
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
	if (aos_sem_new(&internal->sem, 0) != 0) {
		aos_mutex_free(&internal->mutex);
		free(internal);
		return OSAL_ENOMEM;
	}

	internal->waiters = 0;
	internal->all_done = 0;
	com->completion = internal;
	return OSAL_SUCCESS;
}

void osal_completion_reinit(osal_completion *com)
{
	osal_aos_completion *internal;

	if (com == NULL || com->completion == NULL) {
		osal_log("parameter invalid\n");
		return;
	}

	internal = com->completion;
	aos_mutex_lock(&internal->mutex, AOS_WAIT_FOREVER);
	internal->all_done = 0;
	while (aos_sem_wait(&internal->sem, 0) == 0) {
	}
	aos_mutex_unlock(&internal->mutex);
}

void osal_complete(osal_completion *com)
{
	osal_aos_completion *internal;

	if (com == NULL || com->completion == NULL) {
		osal_log("parameter invalid\n");
		return;
	}

	internal = com->completion;
	aos_sem_signal(&internal->sem);
}

void osal_complete_all(osal_completion *com)
{
	osal_aos_completion *internal;

	if (com == NULL || com->completion == NULL) {
		osal_log("parameter invalid\n");
		return;
	}

	internal = com->completion;
	aos_mutex_lock(&internal->mutex, AOS_WAIT_FOREVER);
	internal->all_done = 1;
	aos_mutex_unlock(&internal->mutex);
	aos_sem_signal_all(&internal->sem);
}

void osal_wait_for_completion(osal_completion *com)
{
	osal_aos_completion *internal;
	int wait = 0;

	if (com == NULL || com->completion == NULL) {
		osal_log("parameter invalid\n");
		return;
	}

	internal = com->completion;
	aos_mutex_lock(&internal->mutex, AOS_WAIT_FOREVER);
	if (!internal->all_done) {
		internal->waiters++;
		wait = 1;
	}
	aos_mutex_unlock(&internal->mutex);

	if (wait) {
		(void)aos_sem_wait(&internal->sem, AOS_WAIT_FOREVER);
		aos_mutex_lock(&internal->mutex, AOS_WAIT_FOREVER);
		internal->waiters--;
		aos_mutex_unlock(&internal->mutex);
	}
}

unsigned long osal_wait_for_completion_timeout(osal_completion *com,
					       unsigned long timeout)
{
	osal_aos_completion *internal;
	uint64_t remaining_ticks;
	uint64_t deadline;
	int wait = 0;
	int ret = 0;

	if (com == NULL || com->completion == NULL) {
		osal_log("parameter invalid\n");
		return 0;
	}

	internal = com->completion;
	deadline = timeout == OSAL_TIMEOUT_INFINITE ? 0 :
		(uint64_t)aos_sys_tick_get() + timeout;

	aos_mutex_lock(&internal->mutex, AOS_WAIT_FOREVER);
	if (!internal->all_done) {
		internal->waiters++;
		wait = 1;
	}
	aos_mutex_unlock(&internal->mutex);

	if (wait) {
		ret = timeout == OSAL_TIMEOUT_INFINITE ?
			aos_sem_wait(&internal->sem, AOS_WAIT_FOREVER) :
			osal_aos_sem_wait_ticks(&internal->sem, timeout);
		aos_mutex_lock(&internal->mutex, AOS_WAIT_FOREVER);
		internal->waiters--;
		aos_mutex_unlock(&internal->mutex);
	}

	if (ret != 0) {
		return 0;
	}
	if (timeout == OSAL_TIMEOUT_INFINITE) {
		remaining_ticks = OSAL_TIMEOUT_INFINITE;
	} else {
		remaining_ticks = deadline - (uint64_t)aos_sys_tick_get();
	}
	if (remaining_ticks == 0) {
		remaining_ticks = OSAL_WAIT_COMPLETE_MIN_REMAINING;
	}

	return (unsigned long)remaining_ticks;
}

void osal_complete_destory(osal_completion *com)
{
	osal_aos_completion *internal;

	if (com == NULL || com->completion == NULL) {
		osal_log("parameter invalid\n");
		return;
	}

	internal = com->completion;
	aos_sem_free(&internal->sem);
	aos_mutex_free(&internal->mutex);
	free(internal);
	com->completion = NULL;
}
