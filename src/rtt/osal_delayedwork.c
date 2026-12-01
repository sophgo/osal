#include <rtthread.h>
#include <ipc/workqueue.h>
#include "osal.h"
#include "osal_inner.h"

typedef struct {
	struct rt_workqueue *queue;
	struct rt_work work;
	rt_mutex_t state_mutex;
	rt_mutex_t operation_mutex;
	osal_delayedwork *owner;
	rt_bool_t queued;
	rt_bool_t running;
} osal_rtt_delayed_work;

static void delayedwork_callback(struct rt_work *work, void *work_data)
{
	osal_rtt_delayed_work *internal = work_data;

	(void)work;

	rt_mutex_take(internal->state_mutex, RT_WAITING_FOREVER);
	internal->queued = RT_FALSE;
	internal->running = RT_TRUE;
	rt_mutex_release(internal->state_mutex);

	if (internal->owner->handler != NULL) {
		internal->owner->handler(internal->owner);
	}

	rt_mutex_take(internal->state_mutex, RT_WAITING_FOREVER);
	internal->running = RT_FALSE;
	rt_mutex_release(internal->state_mutex);
}

int osal_delayedwork_init(osal_delayedwork *work,
			  osal_delayedwork_handler handler)
{
	osal_rtt_delayed_work *internal;

	if (work == NULL || handler == NULL || work->work != NULL) {
		osal_log("Invalid parameter\n");
		return OSAL_EINVAL;
	}

	internal = rt_malloc(sizeof(*internal));
	if (internal == NULL) {
		return OSAL_ENOMEM;
	}
	rt_memset(internal, 0, sizeof(*internal));

	internal->owner = work;
	internal->queue = rt_workqueue_create("osal_dwork", 2048,
					      RT_THREAD_PRIORITY_MAX - 2);
	internal->state_mutex = rt_mutex_create("osal_dwork_state",
						RT_IPC_FLAG_PRIO);
	internal->operation_mutex = rt_mutex_create("osal_dwork_op",
						    RT_IPC_FLAG_PRIO);
	if (internal->queue == NULL || internal->state_mutex == NULL ||
	    internal->operation_mutex == NULL) {
		if (internal->queue != NULL) {
			rt_workqueue_destroy(internal->queue);
		}
		if (internal->state_mutex != NULL) {
			rt_mutex_delete(internal->state_mutex);
		}
		if (internal->operation_mutex != NULL) {
			rt_mutex_delete(internal->operation_mutex);
		}
		rt_free(internal);
		return OSAL_ENOMEM;
	}

	rt_work_init(&internal->work, delayedwork_callback, internal);
	work->handler = handler;
	work->work = internal;

	return OSAL_SUCCESS;
}

int osal_delayedwork_schedule(osal_delayedwork *work, int timeout)
{
	osal_rtt_delayed_work *internal;
	rt_err_t ret;

	if (work == NULL || work->work == NULL || timeout < 0) {
		osal_log("Invalid parameter\n");
		return OSAL_EINVAL;
	}
	if ((rt_tick_t)timeout >= RT_TICK_MAX / 2) {
		return OSAL_EOVERFLOW;
	}

	internal = work->work;
	rt_mutex_take(internal->operation_mutex, RT_WAITING_FOREVER);
	rt_mutex_take(internal->state_mutex, RT_WAITING_FOREVER);
	if (internal->queued) {
		rt_mutex_release(internal->state_mutex);
		rt_mutex_release(internal->operation_mutex);
		return OSAL_SUCCESS;
	}
	internal->queued = RT_TRUE;
	rt_mutex_release(internal->state_mutex);

	ret = rt_workqueue_submit_work(internal->queue, &internal->work,
				       (rt_tick_t)timeout);
	if (ret != RT_EOK) {
		rt_mutex_take(internal->state_mutex, RT_WAITING_FOREVER);
		internal->queued = RT_FALSE;
		rt_mutex_release(internal->state_mutex);
		rt_mutex_release(internal->operation_mutex);
		return OSAL_FAILURE;
	}
	rt_mutex_release(internal->operation_mutex);

	return OSAL_SUCCESS;
}

static int delayedwork_cancel_locked(osal_rtt_delayed_work *internal)
{
	for (;;) {
		(void)rt_workqueue_cancel_work_sync(internal->queue,
						    &internal->work);

		rt_mutex_take(internal->state_mutex, RT_WAITING_FOREVER);
		if (!internal->queued && !internal->running) {
			internal->queued = RT_FALSE;
			rt_mutex_release(internal->state_mutex);
			return OSAL_SUCCESS;
		}
		rt_mutex_release(internal->state_mutex);
	}
}

int osal_delayedwork_cancel_sync(osal_delayedwork *work)
{
	osal_rtt_delayed_work *internal;
	int ret;

	if (work == NULL || work->work == NULL) {
		osal_log("Invalid parameter\n");
		return OSAL_EINVAL;
	}

	internal = work->work;
	rt_mutex_take(internal->operation_mutex, RT_WAITING_FOREVER);
	ret = delayedwork_cancel_locked(internal);
	rt_mutex_release(internal->operation_mutex);

	return ret;
}

void osal_delayedwork_destroy(osal_delayedwork *work)
{
	osal_rtt_delayed_work *internal;

	if (work == NULL || work->work == NULL) {
		osal_log("Invalid parameter\n");
		return;
	}

	internal = work->work;
	rt_mutex_take(internal->operation_mutex, RT_WAITING_FOREVER);
	if (delayedwork_cancel_locked(internal) == OSAL_SUCCESS) {
		rt_workqueue_destroy(internal->queue);
		rt_mutex_release(internal->operation_mutex);
		rt_mutex_delete(internal->operation_mutex);
		rt_mutex_delete(internal->state_mutex);
		rt_free(internal);
		work->work = NULL;
	} else {
		rt_mutex_release(internal->operation_mutex);
	}
}
