#include <limits.h>
#include <errno.h>
#include <stdlib.h>
#include <aos/kernel.h>
#include "osal.h"
#include "osal_inner.h"

typedef enum {
	OSAL_AOS_DWORK_IDLE,
	OSAL_AOS_DWORK_TIMER_WAITING,
	OSAL_AOS_DWORK_QUEUEING,
	OSAL_AOS_DWORK_WORK_PENDING,
	OSAL_AOS_DWORK_RESCHEDULE,
} osal_aos_dwork_state;

typedef struct {
	aos_timer_t timer;
	aos_work_t work;
	aos_work_t barrier;
	aos_work_t reschedule;
	aos_sem_t barrier_sem;
	aos_mutex_t mutex;
	aos_mutex_t operation_mutex;
	osal_delayedwork *owner;
	osal_aos_dwork_state state;
	int timer_callback_active;
	int work_running;
} osal_aos_delayed_work;

static void delayed_sched_work(osal_aos_delayed_work *internal);

static void delayed_timer_handler(void *argument, void *unused)
{
	osal_aos_delayed_work *internal = argument;
	int queue_work;

	(void)unused;
	aos_mutex_lock(&internal->mutex, AOS_WAIT_FOREVER);
	internal->timer_callback_active = 1;
	if (internal->state == OSAL_AOS_DWORK_TIMER_WAITING) {
		internal->state = internal->work_running ?
			OSAL_AOS_DWORK_RESCHEDULE :
			OSAL_AOS_DWORK_QUEUEING;
	}
	queue_work = internal->state == OSAL_AOS_DWORK_QUEUEING;
	aos_mutex_unlock(&internal->mutex);

	if (queue_work) {
		delayed_sched_work(internal);
	}

	aos_mutex_lock(&internal->mutex, AOS_WAIT_FOREVER);
	internal->timer_callback_active = 0;
	aos_mutex_unlock(&internal->mutex);
}

static void delayed_sched_work(osal_aos_delayed_work *internal)
{
	int ret;

	aos_mutex_lock(&internal->mutex, AOS_WAIT_FOREVER);
	if (internal->state == OSAL_AOS_DWORK_QUEUEING) {
		ret = aos_work_sched(&internal->work);
		if (ret == 0 || ret == -EBUSY) {
			internal->state = OSAL_AOS_DWORK_WORK_PENDING;
		} else {
			internal->state = OSAL_AOS_DWORK_IDLE;
		}
	}
	aos_mutex_unlock(&internal->mutex);
}

static void delayed_work_handler(void *argument)
{
	osal_aos_delayed_work *internal = argument;
	int reschedule;

	aos_mutex_lock(&internal->mutex, AOS_WAIT_FOREVER);
	internal->work_running = 1;
	aos_mutex_unlock(&internal->mutex);

	if (internal->owner->handler != NULL) {
		internal->owner->handler(internal->owner);
	}

	aos_mutex_lock(&internal->mutex, AOS_WAIT_FOREVER);
	reschedule = internal->state == OSAL_AOS_DWORK_RESCHEDULE;
	if (reschedule) {
		internal->state = OSAL_AOS_DWORK_QUEUEING;
	} else if (internal->state == OSAL_AOS_DWORK_WORK_PENDING) {
		internal->state = OSAL_AOS_DWORK_IDLE;
	}
	internal->work_running = 0;
	aos_mutex_unlock(&internal->mutex);

	if (reschedule) {
		/* Rhino rejects requeueing a work while that work is current.
		 * This different work runs immediately afterward and performs
		 * the requeue on the default workqueue's FIFO tail. */
		(void)aos_work_sched(&internal->reschedule);
	}
}

static void delayed_barrier_handler(void *argument)
{
	osal_aos_delayed_work *internal = argument;

	aos_sem_signal(&internal->barrier_sem);
}

static void delayed_reschedule_handler(void *argument)
{
	osal_aos_delayed_work *internal = argument;

	delayed_sched_work(internal);
}

static void delayed_timer_barrier_handler(void *native_timer, void *argument)
{
	aos_sem_t *completion = argument;

	(void)native_timer;
	aos_sem_signal(completion);
}

static int delayed_timer_settle_sync(aos_timer_t *timer, int destroy)
{
	aos_timer_t barrier = NULL;
	aos_sem_t completion = NULL;
	int ret;

	if (aos_sem_new(&completion, 0) != 0 ||
	    aos_timer_new_ext(&barrier, delayed_timer_barrier_handler,
			      &completion, 1, 0, 0) != 0) {
		if (completion != NULL) {
			aos_sem_free(&completion);
		}
		if (barrier != NULL) {
			aos_timer_free(&barrier);
		}
		return OSAL_ENOMEM;
	}

	ret = aos_timer_stop(timer);
	if (ret == 0 && destroy) {
		aos_timer_free(timer);
	}
	if (ret == 0) {
		/* Rhino timer commands are FIFO.  The barrier callback proves
		 * that a possible target callback and the preceding stop or
		 * delete command have both completed. */
		ret = aos_timer_start(&barrier);
		if (ret == 0) {
			ret = aos_sem_wait(&completion, AOS_WAIT_FOREVER);
		}
	}

	aos_timer_free(&barrier);
	aos_sem_free(&completion);

	return ret == 0 ? OSAL_SUCCESS : OSAL_FAILURE;
}

int osal_delayedwork_init(osal_delayedwork *work,
			  osal_delayedwork_handler handler)
{
	osal_aos_delayed_work *internal;

	if (work == NULL || handler == NULL || work->work != NULL) {
		osal_log("parameter invalid\n");
		return OSAL_EINVAL;
	}

	internal = malloc(sizeof(*internal));
	if (internal == NULL) {
		return OSAL_ENOMEM;
	}
	internal->owner = work;
	internal->state = OSAL_AOS_DWORK_IDLE;
	internal->timer = NULL;
	internal->work = NULL;
	internal->barrier = NULL;
	internal->reschedule = NULL;
	internal->barrier_sem = NULL;
	internal->operation_mutex = NULL;
	internal->mutex = NULL;
	internal->timer_callback_active = 0;
	internal->work_running = 0;

	if (aos_timer_new_ext(&internal->timer, delayed_timer_handler, internal,
			      1, 0, 0) != 0 ||
	    aos_work_init(&internal->work, delayed_work_handler, internal, 0) != 0 ||
	    aos_work_init(&internal->barrier, delayed_barrier_handler, internal,
			  0) != 0 ||
	    aos_work_init(&internal->reschedule, delayed_reschedule_handler,
			  internal, 0) != 0 ||
	    aos_sem_new(&internal->barrier_sem, 0) != 0 ||
	    aos_mutex_new(&internal->operation_mutex) != 0 ||
	    aos_mutex_new(&internal->mutex) != 0) {
		if (internal->timer != NULL) {
			(void)delayed_timer_settle_sync(&internal->timer, 1);
		}
		if (internal->work != NULL) {
			aos_work_destroy(&internal->work);
		}
		if (internal->barrier != NULL) {
			aos_work_destroy(&internal->barrier);
		}
		if (internal->reschedule != NULL) {
			aos_work_destroy(&internal->reschedule);
		}
		if (internal->barrier_sem != NULL) {
			aos_sem_free(&internal->barrier_sem);
		}
		if (internal->operation_mutex != NULL) {
			aos_mutex_free(&internal->operation_mutex);
		}
		free(internal);
		return OSAL_ENOMEM;
	}

	work->handler = handler;
	work->work = internal;
	return OSAL_SUCCESS;
}

int osal_delayedwork_schedule(osal_delayedwork *work, int timeout)
{
	osal_aos_delayed_work *internal;
	uint64_t delay_ms;
	uint64_t hz;

	if (work == NULL || work->work == NULL || timeout < 0) {
		osal_log("parameter invalid\n");
		return OSAL_EINVAL;
	}

	internal = work->work;
	hz = (uint64_t)aos_get_hz();
	delay_ms = ((uint64_t)timeout * 1000ULL + hz - 1ULL) / hz;
	if (delay_ms > INT_MAX) {
		return OSAL_EOVERFLOW;
	}
	aos_mutex_lock(&internal->operation_mutex, AOS_WAIT_FOREVER);
	aos_mutex_lock(&internal->mutex, AOS_WAIT_FOREVER);
	if (internal->state == OSAL_AOS_DWORK_TIMER_WAITING ||
	    internal->state == OSAL_AOS_DWORK_QUEUEING ||
	    (internal->state == OSAL_AOS_DWORK_WORK_PENDING &&
	     !internal->work_running)) {
		aos_mutex_unlock(&internal->mutex);
		aos_mutex_unlock(&internal->operation_mutex);
		return OSAL_SUCCESS;
	}

	if (timeout == 0) {
		internal->state = internal->work_running ?
			OSAL_AOS_DWORK_RESCHEDULE :
			OSAL_AOS_DWORK_QUEUEING;
		aos_mutex_unlock(&internal->mutex);
		aos_mutex_unlock(&internal->operation_mutex);
		if (!internal->work_running) {
			delayed_sched_work(internal);
		}
		return OSAL_SUCCESS;
	}

	internal->state = OSAL_AOS_DWORK_TIMER_WAITING;
	if (aos_timer_change_once(&internal->timer, (int)delay_ms) != 0) {
		internal->state = OSAL_AOS_DWORK_IDLE;
		aos_mutex_unlock(&internal->mutex);
		aos_mutex_unlock(&internal->operation_mutex);
		return OSAL_FAILURE;
	}
	if (aos_timer_start(&internal->timer) != 0) {
		if (internal->state == OSAL_AOS_DWORK_TIMER_WAITING) {
			internal->state = OSAL_AOS_DWORK_IDLE;
		}
		aos_mutex_unlock(&internal->mutex);
		aos_mutex_unlock(&internal->operation_mutex);
		return OSAL_FAILURE;
	}
	aos_mutex_unlock(&internal->mutex);
	aos_mutex_unlock(&internal->operation_mutex);

	return OSAL_SUCCESS;
}

static int delayed_wait_for_work_locked(osal_aos_delayed_work *internal)
{
	int ret;

	if (aos_work_sched(&internal->barrier) != 0) {
		ret = OSAL_FAILURE;
	} else {
		ret = aos_sem_wait(&internal->barrier_sem,
				   AOS_WAIT_FOREVER) == 0 ?
			OSAL_SUCCESS : OSAL_FAILURE;
	}
	return ret;
}

static int delayed_cancel_sync_locked(osal_aos_delayed_work *internal)
{
	int ret;

	for (;;) {
		aos_mutex_lock(&internal->mutex, AOS_WAIT_FOREVER);
		if (internal->state == OSAL_AOS_DWORK_IDLE &&
		    !internal->timer_callback_active) {
			aos_mutex_unlock(&internal->mutex);
			return OSAL_SUCCESS;
		}
		if (internal->timer_callback_active) {
			aos_mutex_unlock(&internal->mutex);
			aos_mutex_unlock(&internal->operation_mutex);
			aos_msleep(1);
			aos_mutex_lock(&internal->operation_mutex,
				       AOS_WAIT_FOREVER);
			continue;
		}
		if (internal->state != OSAL_AOS_DWORK_TIMER_WAITING) {
			aos_mutex_unlock(&internal->mutex);
			if (delayed_wait_for_work_locked(internal) !=
			    OSAL_SUCCESS) {
				return OSAL_FAILURE;
			}
			continue;
		}

		aos_mutex_unlock(&internal->mutex);
		ret = delayed_timer_settle_sync(&internal->timer, 0);
		if (ret != OSAL_SUCCESS) {
			return ret;
		}
	}
}

int osal_delayedwork_cancel_sync(osal_delayedwork *work)
{
	osal_aos_delayed_work *internal;
	int ret;

	if (work == NULL || work->work == NULL) {
		osal_log("parameter invalid\n");
		return OSAL_EINVAL;
	}

	internal = work->work;
	aos_mutex_lock(&internal->operation_mutex, AOS_WAIT_FOREVER);
	ret = delayed_cancel_sync_locked(internal);
	aos_mutex_unlock(&internal->operation_mutex);

	return ret;
}

void osal_delayedwork_destroy(osal_delayedwork *work)
{
	osal_aos_delayed_work *internal;
	int ret;

	if (work == NULL || work->work == NULL) {
		osal_log("parameter invalid\n");
		return;
	}

	internal = work->work;
	aos_mutex_lock(&internal->operation_mutex, AOS_WAIT_FOREVER);
	ret = delayed_cancel_sync_locked(internal);
	if (ret == OSAL_SUCCESS) {
		ret = delayed_timer_settle_sync(&internal->timer, 1);
	}
	if (ret != OSAL_SUCCESS) {
		aos_mutex_unlock(&internal->operation_mutex);
		return;
	}

	aos_work_cancel(&internal->work);
	aos_work_cancel(&internal->barrier);
	aos_work_cancel(&internal->reschedule);
	aos_work_destroy(&internal->work);
	aos_work_destroy(&internal->barrier);
	aos_work_destroy(&internal->reschedule);
	aos_sem_free(&internal->barrier_sem);
	aos_mutex_free(&internal->operation_mutex);
	aos_mutex_free(&internal->mutex);
	free(internal);
	work->work = NULL;
}
