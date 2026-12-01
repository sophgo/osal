#include <rtthread.h>
#include <limits.h>
#include "osal.h"
#include "osal_inner.h"

static long long hrtimer_index;
static long long timer_index;

struct timer_list_info {
	rt_timer_t time_list;
	unsigned long private_data;
	osal_timer *owner;
	volatile rt_bool_t callback_active;
};

struct osal_hrtimer_data {
	rt_timer_t timer;
	osal_hrtimer *owner;
	volatile rt_bool_t callback_active;
};

static int osal_ms_to_ticks(uint64_t ms, rt_tick_t *ticks)
{
	uint64_t value = ((uint64_t)ms * RT_TICK_PER_SECOND + 999ULL) / 1000ULL;

	if (value == 0 || value > RT_TICK_MAX) {
		return OSAL_EOVERFLOW;
	}

	*ticks = (rt_tick_t)value;
	return OSAL_SUCCESS;
}

static void hrtimer_callback(void *parameter)
{
	struct osal_hrtimer_data *data = parameter;
	osal_hrtimer *hrtimer = data->owner;
	rt_tick_t timeout;

	data->callback_active = RT_TRUE;
	if (hrtimer->handler != NULL &&
	    hrtimer->handler(hrtimer) == OSAL_HRTIMER_RESTART) {
		if (osal_ms_to_ticks(hrtimer->interval, &timeout) != OSAL_SUCCESS) {
			goto callback_done;
		}

		rt_timer_control(data->timer, RT_TIMER_CTRL_SET_TIME, &timeout);
		(void)rt_timer_start(data->timer);
	}

callback_done:
	data->callback_active = RT_FALSE;
}

int osal_hrtimer_create(osal_hrtimer *hrtimer)
{
	char name[RT_NAME_MAX];
	rt_tick_t timeout;
	struct osal_hrtimer_data *data;

	if (hrtimer == NULL || hrtimer->timer != NULL ||
	    hrtimer->handler == NULL || hrtimer->interval == 0) {
		osal_log("invalid hrtimer parameter\n");
		return OSAL_EINVAL;
	}
	if (osal_ms_to_ticks(hrtimer->interval, &timeout) != OSAL_SUCCESS) {
		return OSAL_EOVERFLOW;
	}

	data = rt_malloc(sizeof(*data));
	if (data == NULL) {
		return OSAL_ENOMEM;
	}
	data->owner = hrtimer;
	data->timer = NULL;
	data->callback_active = RT_FALSE;

	(void)rt_snprintf(name, sizeof(name), "osal_hrt_%lld", hrtimer_index++);
	data->timer = rt_timer_create(name, hrtimer_callback, data, 1,
				      RT_TIMER_FLAG_ONE_SHOT |
				      RT_TIMER_FLAG_SOFT_TIMER);
	if (data->timer == NULL) {
		rt_free(data);
		return OSAL_ENOMEM;
	}
	hrtimer->timer = data;

	return OSAL_SUCCESS;
}

int osal_hrtimer_start(osal_hrtimer *hrtimer)
{
	struct osal_hrtimer_data *data;
	rt_tick_t timeout;

	if (hrtimer == NULL || hrtimer->timer == NULL ||
	    hrtimer->handler == NULL) {
		return OSAL_EINVAL;
	}

	if (osal_ms_to_ticks(hrtimer->interval, &timeout) != OSAL_SUCCESS) {
		return OSAL_EOVERFLOW;
	}

	data = hrtimer->timer;

	rt_timer_control(data->timer, RT_TIMER_CTRL_SET_TIME, &timeout);
	if (rt_timer_start(data->timer) != RT_EOK) {
		return OSAL_FAILURE;
	}

	return OSAL_SUCCESS;
}

int osal_hrtimer_destroy(osal_hrtimer *hrtimer)
{
	struct osal_hrtimer_data *data;

	if (hrtimer == NULL || hrtimer->timer == NULL) {
		return OSAL_EINVAL;
	}

	data = hrtimer->timer;
	rt_timer_stop(data->timer);
	while (data->callback_active) {
		rt_thread_mdelay(1);
	}
	(void)rt_timer_stop(data->timer);
	if (rt_timer_delete(data->timer) != RT_EOK) {
		return OSAL_FAILURE;
	}
	rt_free(data);
	hrtimer->timer = NULL;
	return OSAL_SUCCESS;
}

static void timer_callback(void *parameter)
{
	struct timer_list_info *info = parameter;

	info->callback_active = RT_TRUE;
	if (info->owner->handler != NULL) {
		info->owner->handler((unsigned long)&info->time_list);
	}
	info->callback_active = RT_FALSE;
}

unsigned long osal_timer_get_private_data(const void *sys_data)
{
	const struct timer_list_info *info;

	if (sys_data == NULL) {
		return 0;
	}

	info = rt_container_of(sys_data, struct timer_list_info, time_list);
	return info->private_data;
}

int osal_timer_init(osal_timer *timer)
{
	struct timer_list_info *info;
	char name[RT_NAME_MAX];
	rt_tick_t timeout;

	if (timer == NULL || timer->timer != NULL || timer->handler == NULL ||
	    timer->interval == 0) {
		osal_log("parameter invalid\n");
		return OSAL_EINVAL;
	}
	if (osal_ms_to_ticks(timer->interval, &timeout) != OSAL_SUCCESS) {
		return OSAL_EOVERFLOW;
	}

	info = rt_malloc(sizeof(*info));
	if (info == NULL) {
		return OSAL_ENOMEM;
	}
	info->private_data = timer->data;
	info->owner = timer;
	info->callback_active = RT_FALSE;
	timer->timer = info;

	(void)rt_snprintf(name, sizeof(name), "osal_timer_%lld", timer_index++);
	info->time_list = rt_timer_create(name, timer_callback, info, 1,
					  RT_TIMER_FLAG_PERIODIC |
					  RT_TIMER_FLAG_SOFT_TIMER);
	if (info->time_list == NULL) {
		rt_free(info);
		timer->timer = NULL;
		return OSAL_ENOMEM;
	}
	if (rt_timer_control(info->time_list, RT_TIMER_CTRL_SET_TIME,
			     &timeout) != RT_EOK) {
		rt_timer_delete(info->time_list);
		rt_free(info);
		timer->timer = NULL;
		return OSAL_FAILURE;
	}

	return OSAL_SUCCESS;
}

int osal_timer_mod(osal_timer *timer, unsigned int interval)
{
	rt_tick_t timeout;
	rt_err_t ret;

	if (timer == NULL || timer->timer == NULL || interval == 0) {
		return OSAL_EINVAL;
	}
	if (osal_ms_to_ticks(interval, &timeout) != OSAL_SUCCESS) {
		return OSAL_EOVERFLOW;
	}

	ret = rt_timer_control(((struct timer_list_info *)timer->timer)->time_list,
			       RT_TIMER_CTRL_SET_TIME, &timeout);
	if (ret != RT_EOK) {
		return OSAL_FAILURE;
	}

	timer->interval = interval;
	ret = rt_timer_start(((struct timer_list_info *)timer->timer)->time_list);
	return (ret == RT_EOK || ret == -RT_ERROR) ? OSAL_SUCCESS :
		OSAL_FAILURE;
}

int osal_timer_start(osal_timer *timer)
{
	rt_err_t ret;

	if (timer == NULL || timer->timer == NULL) {
		return OSAL_EINVAL;
	}

	ret = rt_timer_start(((struct timer_list_info *)timer->timer)->time_list);
	return (ret == RT_EOK || ret == -RT_ERROR) ? OSAL_SUCCESS :
		OSAL_FAILURE;
}

int osal_timer_start_on(osal_timer *timer, unsigned long delay, int cpu)
{
	(void)delay;
	(void)cpu;
	if (timer == NULL || timer->timer == NULL) {
		return OSAL_EINVAL;
	}

	return OSAL_ENOSYS;
}

int osal_timer_stop(osal_timer *timer)
{
	rt_err_t ret;

	if (timer == NULL || timer->timer == NULL) {
		return OSAL_EINVAL;
	}

	ret = rt_timer_stop(((struct timer_list_info *)timer->timer)->time_list);
	if (ret == RT_EOK) {
		return 1;
	}
	if (ret == -RT_ERROR) {
		return 0;
	}

	return OSAL_FAILURE;
}

int osal_timer_destroy(osal_timer *timer)
{
	struct timer_list_info *info;

	if (timer == NULL || timer->timer == NULL) {
		return OSAL_EINVAL;
	}

	info = timer->timer;
	rt_timer_stop(info->time_list);
	while (info->callback_active) {
		rt_thread_mdelay(1);
	}
	(void)rt_timer_stop(info->time_list);
	if (rt_timer_delete(info->time_list) != RT_EOK) {
		return OSAL_FAILURE;
	}
	rt_free(info);
	timer->timer = NULL;
	return OSAL_SUCCESS;
}

int osal_timer_destroy_sync(osal_timer *timer)
{
	return osal_timer_destroy(timer);
}

unsigned int osal_jiffies_to_msecs(const unsigned int n)
{
	uint64_t value = (uint64_t)n * 1000U / RT_TICK_PER_SECOND;

	return value > UINT_MAX ? UINT_MAX : (unsigned int)value;
}

unsigned long osal_msecs_to_jiffies(const unsigned int m)
{
	rt_tick_t ticks;

	if (m == 0) {
		return 0;
	}

	return osal_ms_to_ticks(m, &ticks) == OSAL_SUCCESS ? ticks : RT_TICK_MAX;
}

unsigned long long osal_sched_clock(void)
{
	return (uint64_t)rt_tick_get() * 1000000000ULL / RT_TICK_PER_SECOND;
}

static void osal_ticks_to_timeval(rt_tick_t ticks, osal_timeval *tv)
{
	tv->tv_sec = ticks / RT_TICK_PER_SECOND;
	tv->tv_usec = (ticks % RT_TICK_PER_SECOND) * 1000000L /
		      RT_TICK_PER_SECOND;
}

void osal_gettimeofday(osal_timeval *tv)
{
	if (tv == NULL) {
		return;
	}

	osal_ticks_to_timeval(rt_tick_get(), tv);
}

void osal_time_get_ts64(osal_timeval *tv)
{
	osal_gettimeofday(tv);
}

void osal_time_get_real_ts64(osal_timeval *tv)
{
	osal_gettimeofday(tv);
}

void osal_time_get_boottime_ts64(osal_timeval *tv)
{
	osal_gettimeofday(tv);
}

void osal_time_get_raw_ts64(osal_timeval *tv)
{
	osal_gettimeofday(tv);
}

long osal_timeval_sub(osal_timeval end, osal_timeval start)
{
	long seconds = end.tv_sec - start.tv_sec;
	long useconds = end.tv_usec - start.tv_usec;

	return seconds * 1000000L + useconds;
}

unsigned long long osal_get_jiffies(void)
{
	return rt_tick_get();
}
