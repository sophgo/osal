#include <aos/kernel.h>
#include <drv/irq.h>
#include <aos/debug.h>
#include <stdlib.h>
#include <string.h>
#include "osal.h"
#include "osal_inner.h"
#include "k_api.h"
#include "k_workqueue.h"

#define MAX_IRQ_NAME_LEN 32

#define CONFIG_IRQ_NUM              1023U
#define CONFIG_REAL_IRQ_CNT         105


/*
 * Per-IRQ bookkeeping for the non-reentrant trampoline. AliOS's csi_dev_t
 * only has a single `arg` slot which we need for the trampoline itself, so
 * the user handler + user dev pair is kept here.
 */
struct osal_irq_entry {
	osal_irq_handler handler;
	osal_irq_handler thread_fn;
	void *dev;
	unsigned int irq;
	aos_work_t thread_work;
	int thread_work_valid;
};

static struct osal_irq_entry g_osal_irq_entries[CONFIG_REAL_IRQ_CNT];

// csi_dev_t *g_irq_table[CONFIG_IRQ_NUM];
extern csi_dev_t g_irq_dev_table[CONFIG_REAL_IRQ_CNT];


/*
 * Threaded-IRQ bottom half.
 *
 * Linux-style request_threaded_irq() splits handling in two: the primary
 * handler runs in hard-IRQ context and, when it returns IRQ_WAKE_THREAD,
 * thread_fn is run later from a kernel thread (process context, may sleep).
 *
 * AliOS has no IRQ thread, so the work queue is used as the deferred context:
 * the trampoline calls aos_work_sched() from the ISR and thread_fn runs from
 * the work thread. Scheduling is cheap and ISR-safe, and aos_work_sched()
 * coalesces repeated requests just like a single pending IRQ thread.
 */
static void _osal_irq_thread_work_handler(void *arg)
{
	struct osal_irq_entry *entry = (struct osal_irq_entry *)arg;

	if (entry->thread_fn != NULL) {
		(void)entry->thread_fn((int)entry->irq, entry->dev);
	}
}

/*
 * Non-reentrant IRQ trampoline.
 *
 * AliOS dispatches IRQs from do_irq() with global interrupts enabled, so a
 * higher-priority interrupt can preempt (reenter) an ISR. Drivers written
 * for Linux-style "ISR runs with IRQs off" semantics break under that model.
 *
 * Wrap every user handler registered via osal_irq_request(): save & disable
 * IRQs before invoking the user handler, restore afterwards. csi_irq_save()
 * returns the previous MSTATUS, so a handler running inside a nested context
 * still restores the correct state.
 */
static void _osal_irq_trampoline(uint32_t irqn, void *arg)
{
	unsigned int irq_state;
	struct osal_irq_entry *entry = &g_osal_irq_entries[irqn];
	osal_irq_handler handler = entry->handler;
	void *dev = entry->dev;
	int ret;

	/*
	 * When no primary handler is registered (handler == NULL, thread_fn
	 * set) emulate Linux's irq_default_primary_handler which simply wakes
	 * the thread.
	 */
	irq_state = csi_irq_save();
	ret = (handler != NULL) ? handler((int)irqn, dev) : OSAL_IRQ_WAKE_THREAD;
	csi_irq_restore(irq_state);

	/*
	 * aos_work_sched() (dly == 0) returns non-zero when the work is already
	 * queued (-EINVAL / RHINO_WORKQUEUE_WORK_EXIST) or currently running
	 * (-EPERM / RHINO_WORKQUEUE_WORK_RUNNING). Both mean the bottom half is
	 * already pending, so coalescing is the expected behaviour and not an
	 * error for a re-fired IRQ.
	 */
	if (ret == OSAL_IRQ_WAKE_THREAD && entry->thread_work_valid) {
		(void)aos_work_sched(&entry->thread_work);
	}
	(void)arg;
}

void *osal_irq_get_private_dev(void *param_dev)
{
    if (param_dev == NULL) {
        osal_log("Invalid parameter! caller: %p\n", __builtin_return_address(0));
        return NULL;
    }

    return param_dev;
}

int osal_irq_request(unsigned int irq, osal_irq_handler handler, osal_irq_handler thread_fn,
    const char *name, void *dev)
{
    struct osal_irq_entry *entry;

    /*
     * Register the non-reentrant trampoline as the CSI-level handler; the
     * real user handler/dev pair is kept in g_osal_irq_entries so the
     * trampoline can invoke it with IRQs disabled (see _osal_irq_trampoline).
     *
     * A NULL handler with a non-NULL thread_fn is legal (Linux installs
     * irq_default_primary_handler in that case); the trampoline emulates it.
     */
    if (irq >= CONFIG_REAL_IRQ_CNT || (handler == NULL && thread_fn == NULL)) {
        osal_log("Invalid parameter! caller: %p\n", __builtin_return_address(0));
        return OSAL_FAILURE;
    }

    entry = &g_osal_irq_entries[irq];
    if (entry->thread_work_valid) {
        /* Previous registration was not freed; drop it before re-arming. */
        (void)aos_work_cancel(&entry->thread_work);
        aos_work_destroy(&entry->thread_work);
        entry->thread_work_valid = 0;
    }

    entry->handler = handler;
    entry->thread_fn = thread_fn;
    entry->dev = dev;
    entry->irq = irq;

    if (thread_fn != NULL) {
        if (aos_work_init(&entry->thread_work, _osal_irq_thread_work_handler, entry, 0) != 0) {
            osal_log("irq %u: failed to init threaded handler! caller: %p\n",
                     irq, __builtin_return_address(0));
            entry->handler = NULL;
            entry->thread_fn = NULL;
            entry->dev = NULL;
            return OSAL_FAILURE;
        }
        entry->thread_work_valid = 1;
    }

    csi_irq_attach2(irq, _osal_irq_trampoline, &g_irq_dev_table[irq], NULL);
    csi_irq_enable(irq);

    return OSAL_SUCCESS;
}

void osal_irq_free(unsigned int irq, void *dev)
{
    struct osal_irq_entry *entry;

    if (dev == NULL) {
        osal_log("Invalid parameter! caller: %p\n", __builtin_return_address(0));
        return;
    }

    if (irq >= CONFIG_REAL_IRQ_CNT) {
        osal_log("Invalid parameter! caller: %p\n", __builtin_return_address(0));
        return;
    }

    entry = &g_osal_irq_entries[irq];

    /*
     * Detach first so no new thread work can be queued, then cancel/destroy
     * the pending threaded handler before releasing the entry.
     */
    csi_irq_detach(irq);
    csi_irq_disable(irq);

    if (entry->thread_work_valid) {
        (void)aos_work_cancel(&entry->thread_work);
        aos_work_destroy(&entry->thread_work);
        entry->thread_work_valid = 0;
    }

    entry->handler = NULL;
    entry->thread_fn = NULL;
    entry->dev = NULL;
}

int osal_irq_set_priority(unsigned int irq, unsigned short priority)
{
    csi_irq_priority(irq, priority);
    return OSAL_SUCCESS;
}

int osal_irq_set_affinity(unsigned int irq, const char *name, int cpu_mask)
{
    (void)irq;
    (void)name;
    (void)cpu_mask;

    /* Rhino on CV190x has no Linux-compatible IRQ affinity hint. */
    return OSAL_ENOSYS;
}

void osal_irq_restore(unsigned int irq_status)
{
    csi_irq_restore(irq_status);
}

int osal_in_interrupt(void)
{
    return csi_irq_context();
}

void osal_irq_enable(unsigned int irq)
{
    csi_irq_enable(irq);
}

void osal_irq_disable(unsigned int irq)
{
    csi_irq_disable(irq);
}

/*
 * Tasklet Implementation Notes for AliOS:
 *
 * In Linux, tasklets are a bottom-half mechanism that runs in softirq context,
 * executing soon after the hardware IRQ handler completes. They provide deferred
 * interrupt processing with minimal latency.
 *
 * AliOS does not have a direct softirq equivalent. This implementation uses
 * aos_work_t (work queue) as the closest approximation:
 *
 * - aos_work_t: Executes in a dedicated work thread context, scheduled by the
 *               kernel scheduler. Lower latency than timers, but not as immediate
 *               as true softirq. Can sleep/block if needed.
 *
 * Alternative considered but NOT used:
 * - aos_timer: Would introduce a fixed 1-tick delay, which violates tasklet's
 *              "execute as soon as possible" semantic.
 *
 * Trade-offs:
 * + Work queue provides reasonably quick execution after IRQ
 * + Maintains RTOS thread context (can use mutexes, sleep, etc.)
 * - Slightly higher latency than true softirq (subject to thread scheduling)
 * - Not running in atomic context like Linux tasklets
 */

typedef struct {
    aos_work_t work;
    aos_work_t barrier;
    aos_sem_t completion;
    osal_tasklet *owner;
} osal_aos_tasklet;

static void osal_tasklet_work_handler(void *arg)
{
    osal_aos_tasklet *internal = (osal_aos_tasklet *)arg;

    if (internal->owner->handler != NULL) {
        internal->owner->handler(internal->owner->data);
    }
}

static void osal_tasklet_barrier_handler(void *arg)
{
    aos_sem_t *completion = arg;

    (void)aos_sem_signal(completion);
}

int osal_tasklet_init(osal_tasklet *tasklet)
{
    osal_aos_tasklet *internal;

    if (tasklet == NULL || tasklet->tasklet != NULL) {
        osal_log("parameter invalid! caller: %p\n", __builtin_return_address(0));
        return OSAL_FAILURE;
    }

    internal = malloc(sizeof(*internal));
    if (internal == NULL) {
        return OSAL_ENOMEM;
    }
    internal->work = NULL;
    internal->barrier = NULL;
    internal->completion = NULL;
    internal->owner = tasklet;

    if (aos_work_init(&internal->work, osal_tasklet_work_handler, internal, 0) != 0) {
        free(internal);
        return OSAL_ENOMEM;
    }
    if (aos_work_init(&internal->barrier, osal_tasklet_barrier_handler,
                      &internal->completion, 0) != 0) {
        aos_work_destroy(&internal->work);
        free(internal);
        return OSAL_ENOMEM;
    }
    if (aos_sem_new(&internal->completion, 0) != 0) {
        aos_work_destroy(&internal->work);
        aos_work_destroy(&internal->barrier);
        free(internal);
        return OSAL_ENOMEM;
    }

    tasklet->tasklet = internal;

    return OSAL_SUCCESS;
}

int osal_tasklet_update(osal_tasklet *tasklet)
{
    if (tasklet == NULL || tasklet->tasklet == NULL) {
        osal_log("parameter invalid! caller: %p\n", __builtin_return_address(0));
        return OSAL_FAILURE;
    }

    if (osal_tasklet_kill(tasklet) != OSAL_SUCCESS) {
        return OSAL_FAILURE;
    }

    return osal_tasklet_init(tasklet);
}

int osal_tasklet_schedule(osal_tasklet *tasklet)
{
    osal_aos_tasklet *internal;
    int ret;

    if (tasklet == NULL || tasklet->tasklet == NULL) {
        osal_log("parameter invalid! caller: %p\n", __builtin_return_address(0));
        return OSAL_FAILURE;
    }

    internal = tasklet->tasklet;

    ret = aos_work_sched(&internal->work);
    if (ret != 0 && ret != -EBUSY) {
        //osal_log("osal_tasklet_schedule failed! caller: %p\n", __builtin_return_address(0));
        return OSAL_FAILURE;
    }

    return OSAL_SUCCESS;
}

int osal_tasklet_kill(osal_tasklet *tasklet)
{
    osal_aos_tasklet *internal;
    int ret;

    if (tasklet == NULL || tasklet->tasklet == NULL) {
        osal_log("parameter invalid! caller: %p\n", __builtin_return_address(0));
        return OSAL_FAILURE;
    }

    internal = tasklet->tasklet;
    ret = aos_work_sched(&internal->barrier);
    if (ret == 0) {
        ret = aos_sem_wait(&internal->completion, AOS_WAIT_FOREVER);
    }
    if (ret != 0) {
        return OSAL_FAILURE;
    }

    (void)aos_work_cancel(&internal->work);
    (void)aos_work_cancel(&internal->barrier);
    aos_work_destroy(&internal->work);
    aos_work_destroy(&internal->barrier);
    aos_sem_free(&internal->completion);
    free(internal);
    tasklet->tasklet = NULL;

    return OSAL_SUCCESS;
}
