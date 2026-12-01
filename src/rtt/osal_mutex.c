#include <rtthread.h>
#include <stdio.h>
#include <limits.h>
#include "osal.h"
#include "osal_inner.h"

static long long mutex_index = 0;

static int osal_rtt_ms_to_ticks(unsigned int ms, rt_tick_t *ticks)
{
	uint64_t value = ((uint64_t)ms * RT_TICK_PER_SECOND + 999ULL) / 1000ULL;

	if (value >= RT_TICK_MAX) {
		return OSAL_EOVERFLOW;
	}
	*ticks = (rt_tick_t)value;
	return OSAL_SUCCESS;
}

int osal_mutex_init(osal_mutex *mutex)
{
	char name[RT_NAME_MAX];

	if (mutex == NULL || mutex->mutex != NULL) {
		osal_log("mutex parameter invalid!\n");
		return OSAL_EINVAL;
	}

	(void)snprintf(name, sizeof(name), "mutex_%lld", mutex_index++);
	mutex->mutex = rt_mutex_create(name, RT_IPC_FLAG_PRIO);
	if (mutex->mutex == NULL) {
		osal_log("init mutex[%s] failed\n", name);
		return OSAL_ENOMEM;
	}

	return OSAL_SUCCESS;
}

int osal_mutex_lock(osal_mutex *mutex)
{
	rt_err_t ret;

	if (mutex == NULL || mutex->mutex == NULL) {
		osal_log("mutex parameter invalid!\n");
		return OSAL_EINVAL;
	}

	ret = rt_mutex_take((rt_mutex_t)mutex->mutex, RT_WAITING_FOREVER);
	if (ret != RT_EOK) {
		osal_log("lock mutex failed, ret=%ld\n", (long)ret);
		return OSAL_FAILURE;
	}

	return OSAL_SUCCESS;
}

int osal_mutex_lock_interruptible(osal_mutex *mutex)
{
	rt_err_t ret;

	if (mutex == NULL || mutex->mutex == NULL) {
		osal_log("mutex parameter invalid!\n");
		return OSAL_EINVAL;
	}

	ret = rt_mutex_take_interruptible((rt_mutex_t)mutex->mutex,
					  RT_WAITING_FOREVER);
	if (ret != RT_EOK) {
		return OSAL_EINTR;
	}

	return OSAL_SUCCESS;
}

int osal_mutex_lock_timeout(osal_mutex *mutex, unsigned int timeout)
{
	rt_err_t ret;
	uint64_t deadline;
	rt_tick_t timeout_ticks;
	rt_int32_t wait;

	if (mutex == NULL || mutex->mutex == NULL) {
		osal_log("mutex parameter invalid!\n");
		return OSAL_EINVAL;
	}

	if (timeout == 0) {
		return rt_mutex_take((rt_mutex_t)mutex->mutex, 0) == RT_EOK ?
			OSAL_SUCCESS : OSAL_ETIMEDOUT;
	}
	if (osal_rtt_ms_to_ticks(timeout, &timeout_ticks) != OSAL_SUCCESS) {
		return OSAL_EOVERFLOW;
	}

	deadline = (uint64_t)rt_tick_get() + timeout_ticks;
	for (;;) {
		uint64_t remaining_ticks = deadline - (uint64_t)rt_tick_get();

		if (remaining_ticks == 0) {
			return OSAL_ETIMEDOUT;
		}

		wait = remaining_ticks > INT_MAX ? INT_MAX :
			(rt_int32_t)remaining_ticks;
		ret = rt_mutex_take((rt_mutex_t)mutex->mutex, wait);
		if (ret == RT_EOK) {
			return OSAL_SUCCESS;
		}
		if (ret != -RT_ETIMEOUT) {
			osal_log("mutex_lock_timeout error, ret=%ld\n",
				 (long)ret);
			return OSAL_FAILURE;
		}

		if (remaining_ticks <= (uint64_t)wait) {
			return OSAL_ETIMEDOUT;
		}
	}
}

int osal_mutex_trylock(osal_mutex *mutex)
{
	if (mutex == NULL || mutex->mutex == NULL) {
		osal_log("mutex parameter invalid!\n");
		return FALSE;
	}

	return rt_mutex_trytake((rt_mutex_t)mutex->mutex) == RT_EOK;
}

void osal_mutex_unlock(osal_mutex *mutex)
{
	if (mutex == NULL || mutex->mutex == NULL) {
		osal_log("mutex parameter invalid!\n");
		return;
	}

	if (rt_mutex_release((rt_mutex_t)mutex->mutex) != RT_EOK) {
		osal_log("unlock mutex failed\n");
	}
}

void osal_mutex_destroy(osal_mutex *mutex)
{
	if (mutex == NULL || mutex->mutex == NULL) {
		osal_log("mutex parameter invalid!\n");
		return;
	}

	if (rt_mutex_delete((rt_mutex_t)mutex->mutex) != RT_EOK) {
		osal_log("delete mutex failed\n");
	}
	mutex->mutex = NULL;
}

int osal_mutex_is_locked(osal_mutex *mutex)
{
	rt_err_t ret;

	if (mutex == NULL || mutex->mutex == NULL) {
		osal_log("mutex parameter invalid!\n");
		return FALSE;
	}

	ret = rt_mutex_trytake((rt_mutex_t)mutex->mutex);
	if (ret == RT_EOK) {
		rt_mutex_release((rt_mutex_t)mutex->mutex);
		return FALSE;
	}

	return TRUE;
}
