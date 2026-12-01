#include <aos/kernel.h>
#include <errno.h>
#include "osal.h"
#include "osal_inner.h"

int osal_sem_init(osal_semaphore *sem, int val)
{
	if (sem == NULL || sem->sem != NULL || val < 0) {
		osal_log("val=%d parameter invalid\n", val);
		return OSAL_EINVAL;
	}

	return aos_sem_new((aos_sem_t *)&sem->sem, val);
}

int osal_sem_binary_sem_init(osal_semaphore *sem, int val)
{
	if (sem == NULL || sem->sem != NULL || val < 0 || val > 1) {
		osal_log("binary sem val=%d parameter invalid\n", val);
		return OSAL_EINVAL;
	}

	return osal_sem_init(sem, val);
}

static uint64_t osal_aos_ticks_to_ms_ceil(uint64_t ticks)
{
	const uint64_t hz = (uint64_t)aos_get_hz();

	return (ticks * 1000ULL + hz - 1ULL) / hz;
}

static int osal_aos_sem_wait_ticks(osal_semaphore *sem, uint64_t timeout)
{
	const uint64_t max_wait_ms = AOS_WAIT_FOREVER - 1ULL;
	uint64_t deadline = (uint64_t)aos_sys_tick_get() + timeout;
	int ret;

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

		ret = aos_sem_wait((aos_sem_t *)&sem->sem, (unsigned int)wait_ms);
		if (ret == 0 || ret != -ETIMEDOUT) {
			return ret;
		}
	}
}

int osal_sem_down(osal_semaphore *sem)
{
	if (sem == NULL || sem->sem == NULL) {
		osal_log("sem is null\n");
		return OSAL_EINVAL;
	}

	return aos_sem_wait((aos_sem_t *)&sem->sem, AOS_WAIT_FOREVER);
}

int osal_sem_down_interruptible(osal_semaphore *sem)
{
	/* Rhino has no signal-delivery path; an uninterruptible wait is exact. */
	return osal_sem_down(sem);
}

int osal_sem_trydown(osal_semaphore *sem)
{
	int ret;

	if (sem == NULL || sem->sem == NULL) {
		osal_log("sem is null\n");
		return OSAL_STATUS_NOT_ACQUIRED;
	}

	ret = aos_sem_wait((aos_sem_t *)&sem->sem, 0);
	if (ret == 0) {
		return OSAL_STATUS_ACQUIRED;
	}
	if (ret == -ETIMEDOUT || ret == -EAGAIN) {
		return OSAL_STATUS_NOT_ACQUIRED;
	}

	return ret;
}

int osal_sem_down_timeout(osal_semaphore *sem, unsigned int timeout)
{
	if (sem == NULL || sem->sem == NULL) {
		osal_log("sem is null\n");
		return OSAL_EINVAL;
	}

	return osal_aos_sem_wait_ticks(sem, timeout);
}

void osal_sem_up(osal_semaphore *sem)
{
	if (sem == NULL || sem->sem == NULL) {
		osal_log("sem is null\n");
		return;
	}

	aos_sem_signal((aos_sem_t *)&sem->sem);
}

void osal_sem_destroy(osal_semaphore *sem)
{
	if (sem == NULL || sem->sem == NULL) {
		osal_log("sem is null\n");
		return;
	}

	aos_sem_free((aos_sem_t *)&sem->sem);
}
