#include <aos/kernel.h>
#include <stdlib.h>
#include "osal.h"
#include "osal_inner.h"

typedef struct {
	aos_mutex_t mutex;
	aos_sem_t write_sem;
	unsigned int readers;
} osal_aos_rwlock;

int osal_rwlock_init(osal_rwlock *rw)
{
	osal_aos_rwlock *internal;

	if (rw == NULL || rw->rwlock != NULL) {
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
	if (aos_sem_new(&internal->write_sem, 1) != 0) {
		aos_mutex_free(&internal->mutex);
		free(internal);
		return OSAL_ENOMEM;
	}
	internal->readers = 0;
	rw->rwlock = internal;

	return OSAL_SUCCESS;
}

void osal_rwlock_read_lock(osal_rwlock *rw)
{
	osal_aos_rwlock *internal;

	if (rw == NULL || rw->rwlock == NULL) {
		osal_log("parameter invalid\n");
		return;
	}

	internal = rw->rwlock;
	aos_mutex_lock(&internal->mutex, AOS_WAIT_FOREVER);
	if (++internal->readers == 1) {
		aos_sem_wait(&internal->write_sem, AOS_WAIT_FOREVER);
	}
	aos_mutex_unlock(&internal->mutex);
}

void osal_rwlock_read_unlock(osal_rwlock *rw)
{
	osal_aos_rwlock *internal;

	if (rw == NULL || rw->rwlock == NULL) {
		osal_log("parameter invalid\n");
		return;
	}

	internal = rw->rwlock;
	aos_mutex_lock(&internal->mutex, AOS_WAIT_FOREVER);
	if (internal->readers > 0 && --internal->readers == 0) {
		aos_sem_signal(&internal->write_sem);
	}
	aos_mutex_unlock(&internal->mutex);
}

void osal_rwlock_write_lock(osal_rwlock *rw)
{
	osal_aos_rwlock *internal;

	if (rw == NULL || rw->rwlock == NULL) {
		osal_log("parameter invalid\n");
		return;
	}

	internal = rw->rwlock;
	aos_sem_wait(&internal->write_sem, AOS_WAIT_FOREVER);
}

void osal_rwlock_write_unlock(osal_rwlock *rw)
{
	osal_aos_rwlock *internal;

	if (rw == NULL || rw->rwlock == NULL) {
		osal_log("parameter invalid\n");
		return;
	}

	internal = rw->rwlock;
	aos_sem_signal(&internal->write_sem);
}

void osal_rwlock_destory(osal_rwlock *rw)
{
	osal_aos_rwlock *internal;

	if (rw == NULL || rw->rwlock == NULL) {
		osal_log("parameter invalid\n");
		return;
	}

	internal = rw->rwlock;
	aos_sem_free(&internal->write_sem);
	aos_mutex_free(&internal->mutex);
	free(internal);
	rw->rwlock = NULL;
}
