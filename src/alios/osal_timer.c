#include <errno.h>
#include <limits.h>
#include <aos/kernel.h>
#include "osal.h"
#include "osal_inner.h"

#define NS_TO_US 1000ULL

struct osal_timer_data {
	aos_timer_t timer;
	unsigned long private_data;
	int active;
};

struct osal_hrtimer_data {
	aos_timer_t timer;
	osal_hrtimer *owner;
};

static void osal_timer_barrier_handler(void *native_timer, void *argument)
{
	aos_sem_t *completion = argument;

	(void)native_timer;
	(void)aos_sem_signal(completion);
}

static int osal_aos_timer_destroy_sync(aos_timer_t *timer)
{
	aos_timer_t barrier = NULL;
	aos_sem_t completion = NULL;
	int ret;

	if (aos_sem_new(&completion, 0) != 0 ||
	    aos_timer_new_ext(&barrier, osal_timer_barrier_handler,
			      &completion, 1, 0, 0) != 0) {
		if (completion != NULL) {
			aos_sem_free(&completion);
		}
		if (barrier != NULL) {
			aos_timer_free(&barrier);
		}
		return OSAL_ENOMEM;
	}

	(void)aos_timer_stop(timer);
	aos_timer_free(timer);

	/* Rhino timer commands are FIFO.  The barrier callback proves that the
	 * preceding stop/delete commands have been processed by timer_task. */
	ret = aos_timer_start(&barrier);
	if (ret == 0) {
		ret = aos_sem_wait(&completion, AOS_WAIT_FOREVER);
	}
	aos_timer_free(&barrier);
	aos_sem_free(&completion);

	return ret == 0 ? OSAL_SUCCESS : OSAL_FAILURE;
}

static int osal_aos_interval_valid(unsigned long interval)
{
	return interval > 0 && interval <= INT_MAX;
}

static void osal_hrtimer_callback(void *native_timer, void *argument)
{
	struct osal_hrtimer_data *data = argument;

	(void)native_timer;
	if (data->owner->handler != NULL &&
	    data->owner->handler(data->owner) == OSAL_HRTIMER_RESTART &&
	    osal_aos_interval_valid(data->owner->interval)) {
		aos_timer_change_once(&data->timer, data->owner->interval);
		(void)aos_timer_start(&data->timer);
	}
}

int osal_hrtimer_create(osal_hrtimer *hrtimer)
{
	struct osal_hrtimer_data *data;

	if (hrtimer == NULL || hrtimer->timer != NULL ||
	    hrtimer->handler == NULL || hrtimer->interval == 0) {
		osal_log("parameter invalid\n");
		return OSAL_EINVAL;
	}
	if (!osal_aos_interval_valid(hrtimer->interval)) {
		return OSAL_EOVERFLOW;
	}

	data = malloc(sizeof(*data));
	if (data == NULL) {
		return OSAL_ENOMEM;
	}
	data->owner = hrtimer;
	data->timer = NULL;

	if (aos_timer_new_ext(&data->timer, osal_hrtimer_callback, data, 1, 0,
			      0) != 0) {
		free(data);
		return OSAL_ENOMEM;
	}
	hrtimer->timer = data;

	return OSAL_SUCCESS;
}

int osal_hrtimer_start(osal_hrtimer *hrtimer)
{
	struct osal_hrtimer_data *data;

	if (hrtimer == NULL || hrtimer->timer == NULL) {
		return OSAL_EINVAL;
	}

	data = hrtimer->timer;
	if (!osal_aos_interval_valid(hrtimer->interval)) {
		return OSAL_EOVERFLOW;
	}

	aos_timer_change_once(&data->timer, hrtimer->interval);
	return aos_timer_start(&data->timer);
}

int osal_hrtimer_destroy(osal_hrtimer *hrtimer)
{
	struct osal_hrtimer_data *data;
	int ret;

	if (hrtimer == NULL || hrtimer->timer == NULL) {
		return OSAL_EINVAL;
	}

	data = hrtimer->timer;
	ret = osal_aos_timer_destroy_sync(&data->timer);
	free(data);
	hrtimer->timer = NULL;

	return ret;
}

static void osal_timer_callback(void *native_timer, void *argument)
{
	osal_timer *timer = argument;
	struct osal_timer_data *data;

	(void)native_timer;
	if (timer->handler != NULL) {
		data = timer->timer;
		timer->handler((unsigned long)&data->timer);
	}
}

unsigned long osal_timer_get_private_data(const void *sys_data)
{
	const struct osal_timer_data *data;

	if (sys_data == NULL) {
		return 0;
	}

	data = osal_container_of(sys_data, struct osal_timer_data, timer);
	return data->private_data;
}

int osal_timer_init(osal_timer *timer)
{
	struct osal_timer_data *data;

	if (timer == NULL || timer->timer != NULL || timer->handler == NULL ||
	    timer->interval == 0) {
		osal_log("parameter invalid\n");
		return OSAL_EINVAL;
	}
	if (timer->interval > INT_MAX) {
		return OSAL_EOVERFLOW;
	}

	data = malloc(sizeof(*data));
	if (data == NULL) {
		return OSAL_ENOMEM;
	}
	data->private_data = timer->data;
	data->timer = NULL;
	data->active = 0;
	timer->timer = data;

	if (aos_timer_new_ext(&data->timer, osal_timer_callback, timer,
			      timer->interval, 1, 0) != 0) {
		free(data);
		timer->timer = NULL;
		return OSAL_ENOMEM;
	}

	return OSAL_SUCCESS;
}

int osal_timer_mod(osal_timer *timer, unsigned int interval)
{
	struct osal_timer_data *data;
	int ret;

	if (timer == NULL || timer->timer == NULL || interval == 0) {
		return OSAL_EINVAL;
	}
	if (interval > INT_MAX) {
		return OSAL_EOVERFLOW;
	}

	data = timer->timer;
	ret = aos_timer_change(&data->timer, interval);
	if (ret != 0) {
		return ret;
	}
	timer->interval = interval;

	ret = aos_timer_start(&data->timer);
	if (ret == 0 || ret == -EBUSY) {
		data->active = 1;
		return OSAL_SUCCESS;
	}

	return ret;
}

int osal_timer_start(osal_timer *timer)
{
	struct osal_timer_data *data;
	int ret;

	if (timer == NULL || timer->timer == NULL) {
		return OSAL_EINVAL;
	}

	data = timer->timer;
	ret = aos_timer_start(&data->timer);
	if (ret == 0 || ret == -EBUSY) {
		data->active = 1;
		return OSAL_SUCCESS;
	}

	return ret;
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
	struct osal_timer_data *data;
	int was_active;
	int ret;

	if (timer == NULL || timer->timer == NULL) {
		return OSAL_EINVAL;
	}

	data = timer->timer;
	was_active = data->active;
	ret = aos_timer_stop(&data->timer);
	if (ret != 0) {
		return ret;
	}
	data->active = 0;

	return was_active ? 1 : 0;
}

static int osal_timer_destroy_common(osal_timer *timer)
{
	struct osal_timer_data *data;
	int ret;

	data = timer->timer;
	ret = osal_aos_timer_destroy_sync(&data->timer);
	free(data);
	timer->timer = NULL;

	return ret;
}

int osal_timer_destroy(osal_timer *timer)
{
	if (timer == NULL || timer->timer == NULL) {
		return OSAL_EINVAL;
	}

	return osal_timer_destroy_common(timer);
}

int osal_timer_destroy_sync(osal_timer *timer)
{
	if (timer == NULL || timer->timer == NULL) {
		return OSAL_EINVAL;
	}

	return osal_timer_destroy_common(timer);
}

unsigned long long osal_sched_clock(void)
{
	return aos_now();
}

unsigned long long osal_get_jiffies(void)
{
	return aos_sys_tick_get();
}

unsigned long osal_msecs_to_jiffies(const unsigned int m)
{
	return aos_kernel_ms2tick(m);
}

unsigned int osal_jiffies_to_msecs(const unsigned int n)
{
	uint64_t value = aos_kernel_tick2ms(n);

	return value > UINT_MAX ? UINT_MAX : (unsigned int)value;
}

static void osal_now_to_timeval(unsigned long long now_ns, osal_timeval *tv)
{
	tv->tv_sec = now_ns / 1000000000ULL;
	tv->tv_usec = now_ns % 1000000000ULL / NS_TO_US;
}

void osal_gettimeofday(osal_timeval *tv)
{
	if (tv == NULL) {
		return;
	}

	osal_now_to_timeval(aos_now(), tv);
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
