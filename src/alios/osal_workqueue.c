#include <stdlib.h>
#include <errno.h>
#include <aos/kernel.h>
#include "osal.h"
#include "osal_inner.h"

typedef struct {
	aos_work_t work;
	aos_work_t barrier;
	aos_sem_t flush_sem;
	aos_mutex_t flush_mutex;
} osal_aos_work;

static void osal_work_handler(void *argument)
{
	osal_workqueue *work = argument;

	if (work->handler != NULL) {
		work->handler(work);
	}
}

static void osal_work_barrier(void *argument)
{
	osal_aos_work *internal = argument;

	aos_sem_signal(&internal->flush_sem);
}

int osal_workqueue_init(osal_workqueue *work, osal_workqueue_handler handler)
{
	osal_aos_work *internal;

	if (work == NULL || handler == NULL || work->work != NULL) {
		osal_log("parameter invalid\n");
		return OSAL_EINVAL;
	}

	internal = malloc(sizeof(*internal));
	if (internal == NULL) {
		return OSAL_ENOMEM;
	}
	internal->work = NULL;
	internal->barrier = NULL;
	internal->flush_sem = NULL;
	internal->flush_mutex = NULL;

	if (aos_work_init(&internal->work, osal_work_handler, work, 0) != 0) {
		free(internal);
		return OSAL_ENOMEM;
	}
	if (aos_work_init(&internal->barrier, osal_work_barrier, internal, 0) != 0) {
		aos_work_destroy(&internal->work);
		free(internal);
		return OSAL_ENOMEM;
	}
	if (aos_sem_new(&internal->flush_sem, 0) != 0) {
		aos_work_destroy(&internal->work);
		aos_work_destroy(&internal->barrier);
		free(internal);
		return OSAL_ENOMEM;
	}
	if (aos_mutex_new(&internal->flush_mutex) != 0) {
		aos_work_destroy(&internal->work);
		aos_work_destroy(&internal->barrier);
		aos_sem_free(&internal->flush_sem);
		free(internal);
		return OSAL_ENOMEM;
	}

	work->handler = handler;
	work->work = internal;
	work->queue_flag = 1;
	return OSAL_SUCCESS;
}

int osal_workqueue_schedule(osal_workqueue *work)
{
	osal_aos_work *internal;
	int ret;

	if (work == NULL || work->work == NULL) {
		osal_log("parameter invalid\n");
		return OSAL_EINVAL;
	}

	internal = work->work;
	ret = aos_work_sched(&internal->work);
	if (ret == 0 || ret == -EBUSY) {
		return OSAL_SUCCESS;
	}

	osal_log("schedule work failed, ret=%d\n", ret);
	return ret;
}

int osal_workqueue_schedule_highpri(osal_workqueue *work)
{
	/* Rhino exposes one default workqueue priority in this OSAL build. */
	return osal_workqueue_schedule(work);
}

int osal_workqueue_flush(osal_workqueue *work)
{
	osal_aos_work *internal;
	int ret;

	if (work == NULL || work->work == NULL) {
		osal_log("parameter invalid\n");
		return OSAL_EINVAL;
	}

	internal = work->work;
	aos_mutex_lock(&internal->flush_mutex, AOS_WAIT_FOREVER);
	ret = aos_work_sched(&internal->barrier);
	if (ret != 0 && ret != -EBUSY) {
		aos_mutex_unlock(&internal->flush_mutex);
		return OSAL_FAILURE;
	}

	ret = aos_sem_wait(&internal->flush_sem, AOS_WAIT_FOREVER);
	aos_mutex_unlock(&internal->flush_mutex);

	return ret == 0 ? OSAL_SUCCESS : OSAL_FAILURE;
}

void osal_workqueue_destroy(osal_workqueue *work)
{
	osal_aos_work *internal;

	if (work == NULL || work->work == NULL) {
		osal_log("parameter invalid\n");
		return;
	}

	internal = work->work;
	(void)osal_workqueue_flush(work);
	aos_work_cancel(&internal->work);
	aos_work_cancel(&internal->barrier);
	aos_work_destroy(&internal->work);
	aos_work_destroy(&internal->barrier);
	aos_sem_free(&internal->flush_sem);
	aos_mutex_free(&internal->flush_mutex);
	free(internal);
	work->work = NULL;
	work->queue_flag = 0;
}
