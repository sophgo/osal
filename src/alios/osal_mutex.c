#include <errno.h>
#include <stdlib.h>
#include <aos/kernel.h>
#include "osal.h"
#include "osal_inner.h"

typedef struct {
	aos_sem_t sem;
	aos_mutex_t state_mutex;
	aos_task_t owner;
} osal_aos_mutex;

int osal_mutex_init(osal_mutex *mutex)
{
	osal_aos_mutex *internal;

	if (mutex == NULL || mutex->mutex != NULL) {
		osal_log("parameter invalid\n");
		return OSAL_EINVAL;
	}

	internal = malloc(sizeof(*internal));
	if (internal == NULL) {
		return OSAL_ENOMEM;
	}

	if (aos_sem_new(&internal->sem, 1) != 0) {
		free(internal);
		return OSAL_ENOMEM;
	}
	if (aos_mutex_new(&internal->state_mutex) != 0) {
		aos_sem_free(&internal->sem);
		free(internal);
		return OSAL_ENOMEM;
	}
	internal->owner = NULL;
	mutex->mutex = internal;

	return OSAL_SUCCESS;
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

static int osal_mutex_acquire(osal_mutex *mutex, unsigned int timeout_ms,
			      int wait_forever)
{
	osal_aos_mutex *internal;
	const uint64_t max_wait_ms = AOS_WAIT_FOREVER - 1ULL;
	uint64_t deadline;
	int ret;

	internal = mutex->mutex;
	if (!wait_forever && timeout_ms == 0) {
		ret = aos_sem_wait(&internal->sem, AOS_NO_WAIT);
		if (ret != 0)
			return ret;
		goto acquired;
	}

	if (wait_forever) {
		ret = aos_sem_wait(&internal->sem, AOS_WAIT_FOREVER);
		if (ret != 0) {
			return ret;
		}
		goto acquired;
	}

	deadline = (uint64_t)aos_sys_tick_get() +
		   osal_aos_ms_to_ticks_ceil(timeout_ms);

	for (;;) {
		uint64_t now = (uint64_t)aos_sys_tick_get();
		uint64_t remaining_ticks = deadline - now;
		uint64_t wait_ms;

		if (remaining_ticks == 0) {
			return OSAL_ETIMEDOUT;
		}

		wait_ms = osal_aos_ticks_to_ms_ceil(remaining_ticks);
		if (wait_ms > max_wait_ms) {
			wait_ms = max_wait_ms;
		}

		ret = aos_sem_wait(&internal->sem, (unsigned int)wait_ms);
		if (ret == 0) {
			break;
		}
		if (ret != -ETIMEDOUT) {
			return ret;
		}
	}

acquired:
	aos_mutex_lock(&internal->state_mutex, AOS_WAIT_FOREVER);
	internal->owner = aos_task_self();
	aos_mutex_unlock(&internal->state_mutex);

	return OSAL_SUCCESS;
}

int osal_mutex_lock(osal_mutex *mutex)
{
	if (mutex == NULL || mutex->mutex == NULL) {
		osal_log("parameter invalid\n");
		return OSAL_EINVAL;
	}

	return osal_mutex_acquire(mutex, 0, 1);
}

int osal_mutex_lock_interruptible(osal_mutex *mutex)
{
	/* Rhino waits cannot be interrupted by POSIX-style signals. */
	return osal_mutex_lock(mutex);
}

int osal_mutex_lock_timeout(osal_mutex *mutex, unsigned int timeout)
{
	if (mutex == NULL || mutex->mutex == NULL) {
		osal_log("parameter invalid\n");
		return OSAL_EINVAL;
	}

	return osal_mutex_acquire(mutex, timeout, 0);
}

int osal_mutex_trylock(osal_mutex *mutex)
{
	if (mutex == NULL || mutex->mutex == NULL) {
		osal_log("parameter invalid\n");
		return FALSE;
	}

	return osal_mutex_acquire(mutex, 0, 0) == OSAL_SUCCESS;
}

void osal_mutex_unlock(osal_mutex *mutex)
{
	osal_aos_mutex *internal;

	if (mutex == NULL || mutex->mutex == NULL) {
		osal_log("parameter invalid\n");
		return;
	}

	internal = mutex->mutex;
	aos_mutex_lock(&internal->state_mutex, AOS_WAIT_FOREVER);
	if (internal->owner != aos_task_self()) {
		aos_mutex_unlock(&internal->state_mutex);
		osal_log("mutex unlocked by non-owner\n");
		return;
	}
	internal->owner = NULL;
	aos_mutex_unlock(&internal->state_mutex);
	aos_sem_signal(&internal->sem);
}

void osal_mutex_destroy(osal_mutex *mutex)
{
	osal_aos_mutex *internal;

	if (mutex == NULL || mutex->mutex == NULL) {
		osal_log("parameter invalid\n");
		return;
	}

	internal = mutex->mutex;
	aos_mutex_free(&internal->state_mutex);
	aos_sem_free(&internal->sem);
	free(internal);
	mutex->mutex = NULL;
}

int osal_mutex_is_locked(osal_mutex *mutex)
{
	osal_aos_mutex *internal;
	int locked;

	if (mutex == NULL || mutex->mutex == NULL) {
		osal_log("parameter invalid\n");
		return FALSE;
	}

	internal = mutex->mutex;
	aos_mutex_lock(&internal->state_mutex, AOS_WAIT_FOREVER);
	locked = internal->owner != NULL;
	aos_mutex_unlock(&internal->state_mutex);

	return locked;
}
