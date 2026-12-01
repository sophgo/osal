#include <rtthread.h>
#include <ipc/workqueue.h>
#include "osal.h"
#include "osal_inner.h"

#define RTT_WQ_PRI 5

typedef struct {
	struct rt_workqueue *queue;
	struct rt_work work;
	struct rt_work barrier;
	rt_sem_t barrier_sem;
	rt_mutex_t flush_mutex;
} osal_rtt_work;

static void osal_work_func(struct rt_work *work, void *work_data)
{
	osal_workqueue *osal_work = work_data;

	(void)work;
	if (osal_work != NULL && osal_work->handler != NULL) {
		osal_work->handler(osal_work);
	}
}

static void osal_work_barrier_func(struct rt_work *work, void *work_data)
{
	osal_rtt_work *internal = work_data;

	(void)work;
	rt_sem_release(internal->barrier_sem);
}

int osal_workqueue_init(osal_workqueue *work, osal_workqueue_handler handler)
{
	osal_rtt_work *internal;

	if (work == NULL || handler == NULL || work->work != NULL) {
		osal_log("Invalid parameter\n");
		return OSAL_EINVAL;
	}

	internal = rt_malloc(sizeof(*internal));
	if (internal == NULL) {
		return OSAL_ENOMEM;
	}
	rt_memset(internal, 0, sizeof(*internal));

	internal->queue = rt_workqueue_create("osal_wq", 2048,
					      RTT_WQ_PRI);
	internal->barrier_sem = rt_sem_create("osal_wq_bar", 0,
					      RT_IPC_FLAG_FIFO);
	internal->flush_mutex = rt_mutex_create("osal_wq_flush",
						RT_IPC_FLAG_PRIO);
	if (internal->queue == NULL || internal->barrier_sem == NULL ||
	    internal->flush_mutex == NULL) {
		if (internal->queue != NULL) {
			rt_workqueue_destroy(internal->queue);
		}
		if (internal->barrier_sem != NULL) {
			rt_sem_delete(internal->barrier_sem);
		}
		if (internal->flush_mutex != NULL) {
			rt_mutex_delete(internal->flush_mutex);
		}
		rt_free(internal);
		return OSAL_ENOMEM;
	}

	rt_work_init(&internal->work, osal_work_func, work);
	rt_work_init(&internal->barrier, osal_work_barrier_func, internal);
	work->handler = handler;
	work->work = internal;
	work->queue_flag = 1;

	return OSAL_SUCCESS;
}

static int osal_work_queue(osal_workqueue *work, rt_bool_t urgent)
{
	osal_rtt_work *internal;
	rt_err_t ret;

	if (work == NULL || work->work == NULL) {
		osal_log("Invalid parameter\n");
		return OSAL_EINVAL;
	}

	internal = work->work;
	ret = urgent ?
		rt_workqueue_urgent_work(internal->queue, &internal->work) :
		rt_workqueue_dowork(internal->queue, &internal->work);

	/* An already-queued Linux work is successfully retained at its old place. */
	if (ret == RT_EOK || ret == -RT_EBUSY) {
		return OSAL_SUCCESS;
	}

	osal_log("schedule work failed, ret=%ld\n", (long)ret);
	return OSAL_FAILURE;
}

int osal_workqueue_schedule(osal_workqueue *work)
{
	return osal_work_queue(work, RT_FALSE);
}

int osal_workqueue_schedule_highpri(osal_workqueue *work)
{
	return osal_work_queue(work, RT_TRUE);
}

int osal_workqueue_flush(osal_workqueue *work)
{
	osal_rtt_work *internal;
	rt_err_t ret;

	if (work == NULL || work->work == NULL) {
		osal_log("Invalid parameter\n");
		return OSAL_EINVAL;
	}

	internal = work->work;
	rt_mutex_take(internal->flush_mutex, RT_WAITING_FOREVER);
	rt_work_init(&internal->barrier, osal_work_barrier_func, internal);
	ret = rt_workqueue_dowork(internal->queue, &internal->barrier);
	if (ret != RT_EOK && ret != -RT_EBUSY) {
		osal_log("queue flush barrier failed\n");
		rt_mutex_release(internal->flush_mutex);
		return OSAL_FAILURE;
	}

	ret = rt_sem_take(internal->barrier_sem, RT_WAITING_FOREVER);
	rt_mutex_release(internal->flush_mutex);

	return ret == RT_EOK ? OSAL_SUCCESS : OSAL_FAILURE;
}

void osal_workqueue_destroy(osal_workqueue *work)
{
	osal_rtt_work *internal;

	if (work == NULL || work->work == NULL) {
		osal_log("Invalid parameter\n");
		return;
	}

	internal = work->work;
	(void)osal_workqueue_flush(work);
	rt_workqueue_cancel_all_work(internal->queue);
	rt_workqueue_destroy(internal->queue);
	rt_sem_delete(internal->barrier_sem);
	rt_mutex_delete(internal->flush_mutex);
	rt_free(internal);
	work->work = NULL;
	work->queue_flag = 0;
}
