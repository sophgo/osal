#include <osal_test.h>

#ifndef OSAL_STRESS_WORKERS
#define OSAL_STRESS_WORKERS 4
#endif

#ifndef OSAL_STRESS_WORKER_LOOPS
#define OSAL_STRESS_WORKER_LOOPS 1000
#endif

#ifndef OSAL_STRESS_TIMEOUT_LOOPS
#define OSAL_STRESS_TIMEOUT_LOOPS 100
#endif

#ifndef OSAL_STRESS_CHURN_LOOPS
#define OSAL_STRESS_CHURN_LOOPS 200
#endif

#ifndef OSAL_STRESS_RESCHEDULE_LOOPS
#define OSAL_STRESS_RESCHEDULE_LOOPS 50
#endif

#ifndef OSAL_STRESS_STACK_SIZE
#define OSAL_STRESS_STACK_SIZE 8192
#endif

#define OSAL_STRESS_FAIL_MAX 16
#define OSAL_STRESS_WAIT_MS 1000

typedef struct {
    osal_mutex mutex;
    osal_completion started[OSAL_STRESS_WORKERS];
    osal_completion finished[OSAL_STRESS_WORKERS];
    osal_completion release[OSAL_STRESS_WORKERS];
    osal_task *tasks[OSAL_STRESS_WORKERS];
    osal_atomic atomic_counter;
    osal_atomic mutex_counter;
    osal_atomic operation_counter;
} osal_stress_worker_data;

typedef struct {
    osal_atomic callback_count;
} osal_stress_timer_data;

typedef struct {
    osal_delayedwork delayedwork;
    osal_atomic callback_count;
    osal_atomic reschedule_budget;
} osal_stress_delayed_data;

typedef struct {
    osal_workqueue work;
    osal_atomic callback_count;
} osal_stress_work_data;

typedef struct {
    const char *failures[OSAL_STRESS_FAIL_MAX];
    int failure_count;
    int scenario_count;
} osal_stress_result;

static void osal_stress_record_failure(osal_stress_result *result,
                                       const char *name)
{
    int i;

    for (i = 0; i < result->failure_count; i++) {
        if (result->failures[i] == name) {
            return;
        }
    }

    if (result->failure_count < OSAL_STRESS_FAIL_MAX) {
        result->failures[result->failure_count++] = name;
    }
}

static void osal_stress_expect(osal_stress_result *result, int condition,
                               const char *name)
{
    if (!condition) {
        osal_stress_record_failure(result, name);
    }
}

static int osal_stress_worker_entry(void *arg)
{
    osal_stress_worker_data *data = arg;
    int index = (int)osal_atomic_inc_return(&data->operation_counter) - 1;
    int i;

    if (index < 0 || index >= OSAL_STRESS_WORKERS) {
        return OSAL_FAILURE;
    }

    osal_complete(&data->started[index]);

    for (i = 0; i < OSAL_STRESS_WORKER_LOOPS; i++) {
        (void)osal_atomic_inc_return(&data->atomic_counter);

        if (osal_mutex_lock(&data->mutex) == OSAL_SUCCESS) {
            (void)osal_atomic_inc_return(&data->mutex_counter);
            osal_mutex_unlock(&data->mutex);
        }
    }

    osal_complete(&data->finished[index]);

    /*
     * Keep the thread alive until its owner calls destroy(stop_flag=1).
     * This satisfies Linux kthread_stop and gives RTOS backends a join point.
     */
    while (osal_wait_for_completion_timeout(&data->release[index], 1) == 0) {
        if (osal_kthread_should_stop() != OSAL_SUCCESS) {
            return OSAL_SUCCESS;
        }
    }

    return OSAL_SUCCESS;
}

static void osal_stress_run_workers(osal_stress_result *result)
{
    osal_stress_worker_data data;
    char name[32];
    int created = 0;
    int i;
    int ret;

    result->scenario_count++;
    memset(&data, 0, sizeof(data));
    osal_atomic_set(&data.atomic_counter, 0);
    osal_atomic_set(&data.mutex_counter, 0);
    osal_atomic_set(&data.operation_counter, 0);

    ret = osal_mutex_init(&data.mutex);
    if (ret != OSAL_SUCCESS) {
        osal_stress_record_failure(result, "worker mutex init");
        return;
    }

    for (i = 0; i < OSAL_STRESS_WORKERS; i++) {
        if (osal_completion_init(&data.started[i]) != OSAL_SUCCESS ||
            osal_completion_init(&data.finished[i]) != OSAL_SUCCESS ||
            osal_completion_init(&data.release[i]) != OSAL_SUCCESS) {
            osal_stress_record_failure(result, "worker completion init");
            goto worker_cleanup;
        }
    }

    for (i = 0; i < OSAL_STRESS_WORKERS; i++) {
        (void)snprintf(name, sizeof(name), "osal_stress_%d", i);
        data.tasks[i] = osal_kthread_create(osal_stress_worker_entry, &data,
                                            name, OSAL_STRESS_STACK_SIZE);
        if (data.tasks[i] == NULL) {
            osal_stress_record_failure(result, "worker create");
            break;
        }
        created++;

        if (osal_wait_for_completion_timeout(
                &data.started[i],
                osal_msecs_to_jiffies(OSAL_STRESS_WAIT_MS)) == 0) {
            osal_stress_record_failure(result, "worker start");
            break;
        }
    }

    for (i = 0; i < created; i++) {
        if (osal_wait_for_completion_timeout(
                &data.finished[i],
                osal_msecs_to_jiffies(OSAL_STRESS_WAIT_MS)) == 0) {
            osal_stress_record_failure(result, "worker finish");
        }
    }

    osal_stress_expect(result,
                       osal_atomic_read(&data.atomic_counter) ==
                           OSAL_STRESS_WORKERS * OSAL_STRESS_WORKER_LOOPS,
                       "atomic contention total");
    osal_stress_expect(result,
                       osal_atomic_read(&data.mutex_counter) ==
                           OSAL_STRESS_WORKERS * OSAL_STRESS_WORKER_LOOPS,
                       "mutex contention total");

worker_cleanup:
    for (i = 0; i < OSAL_STRESS_WORKERS; i++) {
        if (data.tasks[i] != NULL) {
            osal_kthread_destroy(data.tasks[i], 1);
            data.tasks[i] = NULL;
        }
    }

    for (i = 0; i < OSAL_STRESS_WORKERS; i++) {
        if (data.release[i].completion != NULL) {
            osal_complete_destory(&data.release[i]);
        }
        if (data.finished[i].completion != NULL) {
            osal_complete_destory(&data.finished[i]);
        }
        if (data.started[i].completion != NULL) {
            osal_complete_destory(&data.started[i]);
        }
    }
    osal_mutex_destroy(&data.mutex);
}

static void osal_stress_run_timeouts(osal_stress_result *result)
{
    osal_semaphore semaphore;
    osal_completion completion;
    unsigned long timeout;
    int i;

    result->scenario_count++;
    semaphore.sem = NULL;
    completion.completion = NULL;

    if (osal_sem_init(&semaphore, 0) != OSAL_SUCCESS) {
        osal_stress_record_failure(result, "timeout semaphore init");
        return;
    }
    if (osal_completion_init(&completion) != OSAL_SUCCESS) {
        osal_stress_record_failure(result, "timeout completion init");
        osal_sem_destroy(&semaphore);
        return;
    }

    for (i = 0; i < OSAL_STRESS_TIMEOUT_LOOPS; i++) {
        timeout = 1UL + (unsigned long)(i & 1UL);
        if (osal_sem_down_timeout(&semaphore, timeout) != OSAL_ETIMEDOUT) {
            osal_stress_record_failure(result, "semaphore timeout");
        }

        if (osal_wait_for_completion_timeout(&completion, timeout) != 0) {
            osal_stress_record_failure(result, "completion timeout");
        }

        osal_sem_up(&semaphore);
        if (osal_sem_down_timeout(&semaphore, timeout) != OSAL_SUCCESS) {
            osal_stress_record_failure(result, "semaphore acquire");
        }

        osal_complete(&completion);
        if (osal_wait_for_completion_timeout(&completion, timeout) == 0) {
            osal_stress_record_failure(result, "completion acquire");
        }

        if ((i % 32) == 31) {
            osal_complete_all(&completion);
            if (osal_wait_for_completion_timeout(&completion, timeout) == 0 ||
                osal_wait_for_completion_timeout(&completion, timeout) == 0) {
                osal_stress_record_failure(result, "complete_all durability");
            }
            osal_completion_reinit(&completion);
        }
    }

    osal_complete(&completion);
    if (osal_wait_for_completion_timeout(
            &completion, OSAL_TIMEOUT_INFINITE) != OSAL_TIMEOUT_INFINITE) {
        osal_stress_record_failure(result, "infinite completion success");
    }

    osal_complete_destory(&completion);
    osal_sem_destroy(&semaphore);
}

static void osal_stress_timer_callback(unsigned long sys_data)
{
    osal_stress_timer_data *data =
        (osal_stress_timer_data *)osal_timer_get_private_data(
            (const void *)sys_data);

    if (data != NULL) {
        (void)osal_atomic_inc_return(&data->callback_count);
    }
}

static void osal_stress_run_timers(osal_stress_result *result)
{
    osal_stress_timer_data data;
    osal_timer timer;
    unsigned int interval;
    int i;

    result->scenario_count++;
    memset(&data, 0, sizeof(data));
    osal_atomic_set(&data.callback_count, 0);

    for (i = 0; i < OSAL_STRESS_CHURN_LOOPS; i++) {
        interval = 10U + (unsigned int)(i % 4) * 5U;
        memset(&timer, 0, sizeof(timer));
        timer.handler = osal_stress_timer_callback;
        timer.data = (unsigned long)&data;
        timer.interval = interval;

        if (osal_timer_init(&timer) != OSAL_SUCCESS) {
            osal_stress_record_failure(result, "timer init churn");
            break;
        }
        if (osal_timer_start(&timer) != OSAL_SUCCESS) {
            osal_stress_record_failure(result, "timer start churn");
        }
        if (osal_timer_mod(&timer, interval + 5U) != OSAL_SUCCESS) {
            osal_stress_record_failure(result, "timer mod churn");
        }
        (void)osal_timer_stop(&timer);
        if (osal_timer_destroy_sync(&timer) != OSAL_SUCCESS) {
            osal_stress_record_failure(result, "timer destroy churn");
            break;
        }
    }

    memset(&timer, 0, sizeof(timer));
    timer.handler = osal_stress_timer_callback;
    timer.data = (unsigned long)&data;
    timer.interval = 5U;
    if (osal_timer_init(&timer) != OSAL_SUCCESS) {
        osal_stress_record_failure(result, "timer execution init");
        return;
    }
    if (osal_timer_start(&timer) != OSAL_SUCCESS) {
        osal_stress_record_failure(result, "timer execution start");
    } else {
        msleep(20);
    }
    (void)osal_timer_stop(&timer);
    if (osal_timer_destroy_sync(&timer) != OSAL_SUCCESS) {
        osal_stress_record_failure(result, "timer execution destroy");
    }

    osal_stress_expect(result,
                       osal_atomic_read(&data.callback_count) > 0,
                       "timer callback execution");
}

static void osal_stress_delayed_callback(osal_delayedwork *work)
{
    osal_stress_delayed_data *data = (osal_stress_delayed_data *)work;

    (void)osal_atomic_inc_return(&data->callback_count);
}

static void osal_stress_run_delayed_churn(osal_stress_result *result)
{
    osal_stress_delayed_data data;
    int delay;
    int i;

    result->scenario_count++;
    memset(&data, 0, sizeof(data));
    osal_atomic_set(&data.callback_count, 0);
    osal_atomic_set(&data.reschedule_budget, 0);

    if (osal_delayedwork_init(&data.delayedwork,
                              osal_stress_delayed_callback) != OSAL_SUCCESS) {
        osal_stress_record_failure(result, "delayed work init");
        return;
    }

    for (i = 0; i < OSAL_STRESS_CHURN_LOOPS; i++) {
        delay = (i % 16) == 0 ? 0 :
                (int)osal_msecs_to_jiffies(1U + (unsigned int)(i % 3));
        if (delay < 0) {
            osal_stress_record_failure(result, "delayed work delay");
            break;
        }
        if (osal_delayedwork_schedule(&data.delayedwork, delay) !=
            OSAL_SUCCESS) {
            osal_stress_record_failure(result, "delayed work schedule");
        }

        if ((i % 16) == 0) {
            msleep(20);
        }
        if (osal_delayedwork_cancel_sync(&data.delayedwork) !=
            OSAL_SUCCESS) {
            osal_stress_record_failure(result, "delayed work cancel");
        }
    }

    osal_delayedwork_destroy(&data.delayedwork);
    osal_stress_expect(result,
                       osal_atomic_read(&data.callback_count) > 0,
                       "delayed work callback execution");
}

static void osal_stress_reschedule_callback(osal_delayedwork *work)
{
    osal_stress_delayed_data *data = (osal_stress_delayed_data *)work;

    (void)osal_atomic_inc_return(&data->callback_count);
    if (osal_atomic_dec_return(&data->reschedule_budget) > 0) {
        (void)osal_delayedwork_schedule(work, 0);
    }
}

static void osal_stress_run_execution_reschedule(osal_stress_result *result)
{
    osal_stress_delayed_data data;
    int expected;
    int elapsed;
    int i;

    result->scenario_count++;
    memset(&data, 0, sizeof(data));
    osal_atomic_set(&data.callback_count, 0);
    osal_atomic_set(&data.reschedule_budget, 0);

    if (osal_delayedwork_init(&data.delayedwork,
                              osal_stress_reschedule_callback) !=
        OSAL_SUCCESS) {
        osal_stress_record_failure(result, "reschedule work init");
        return;
    }

    for (i = 0; i < OSAL_STRESS_RESCHEDULE_LOOPS; i++) {
        expected = osal_atomic_read(&data.callback_count) + 3;
        osal_atomic_set(&data.reschedule_budget, 2);
        if (osal_delayedwork_schedule(&data.delayedwork, 0) !=
            OSAL_SUCCESS) {
            osal_stress_record_failure(result, "reschedule initial schedule");
            break;
        }

        for (elapsed = 0;
             elapsed < OSAL_STRESS_WAIT_MS &&
             osal_atomic_read(&data.callback_count) < expected;
             elapsed++) {
            msleep(1);
        }
        if (osal_atomic_read(&data.callback_count) < expected) {
            osal_stress_record_failure(result, "execution-time reschedule");
        }
        if (osal_delayedwork_cancel_sync(&data.delayedwork) !=
            OSAL_SUCCESS) {
            osal_stress_record_failure(result, "reschedule cancel");
        }
    }

    osal_delayedwork_destroy(&data.delayedwork);
}

static void osal_stress_work_callback(osal_workqueue *work)
{
    osal_stress_work_data *data = (osal_stress_work_data *)work;

    (void)osal_atomic_inc_return(&data->callback_count);
}

static void osal_stress_run_workqueue(osal_stress_result *result)
{
    osal_stress_work_data data;
    int before;
    int i;

    result->scenario_count++;
    memset(&data, 0, sizeof(data));
    osal_atomic_set(&data.callback_count, 0);

    if (osal_workqueue_init(&data.work, osal_stress_work_callback) !=
        OSAL_SUCCESS) {
        osal_stress_record_failure(result, "workqueue init");
        return;
    }

    for (i = 0; i < OSAL_STRESS_CHURN_LOOPS; i++) {
        before = osal_atomic_read(&data.callback_count);
        if (((i % 4) == 3) ?
            osal_workqueue_schedule_highpri(&data.work) :
            osal_workqueue_schedule(&data.work)) {
            osal_stress_record_failure(result, "workqueue schedule");
            continue;
        }

        if (osal_workqueue_flush(&data.work) != OSAL_SUCCESS) {
            osal_stress_record_failure(result, "workqueue flush");
        }
        if (osal_atomic_read(&data.callback_count) <= before) {
            osal_stress_record_failure(result, "workqueue callback");
        }
    }

    osal_workqueue_destroy(&data.work);
}

void osal_stress_test(void)
{
    osal_stress_result result;
    unsigned long long start_jiffies;
    unsigned long long end_jiffies;
    unsigned long long elapsed_ms;
    int i;

    memset(&result, 0, sizeof(result));
    start_jiffies = osal_get_jiffies();

    osal_test_log("OSAL stress start: workers=%d loops=%d timeout_loops=%d churn=%d reschedule=%d\n",
                  OSAL_STRESS_WORKERS, OSAL_STRESS_WORKER_LOOPS,
                  OSAL_STRESS_TIMEOUT_LOOPS, OSAL_STRESS_CHURN_LOOPS,
                  OSAL_STRESS_RESCHEDULE_LOOPS);

    osal_stress_run_workers(&result);
    osal_stress_run_timeouts(&result);
    osal_stress_run_timers(&result);
    osal_stress_run_delayed_churn(&result);
    osal_stress_run_execution_reschedule(&result);
    osal_stress_run_workqueue(&result);

    end_jiffies = osal_get_jiffies();
    elapsed_ms = (end_jiffies - start_jiffies) * 1000ULL /
                 (unsigned long long)OSAL_NATIVE_TICK_HZ();

    if (result.failure_count == 0) {
        osal_test_log("[success] OSAL stress passed: scenarios=%d elapsed_ms=%llu\n",
                      result.scenario_count, elapsed_ms);
    } else {
        osal_test_log("[failed] OSAL stress failed: scenarios=%d failures=%d elapsed_ms=%llu\n",
                      result.scenario_count, result.failure_count,
                      elapsed_ms);
        for (i = 0; i < result.failure_count; i++) {
            osal_test_log("  - %s\n", result.failures[i]);
        }
    }
}

OSAL_CMD_EXPORT(osal_stress_test, "Test OSAL stress");
