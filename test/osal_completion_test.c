#include <osal_test.h>

#define STACK_SIZE 4096

typedef struct {
    osal_completion completion;
    volatile int started;
    volatile int done;
} wait_data;

static int blocked_wait_entry(void *arg)
{
    wait_data *data = arg;

    data->started = 1;
    osal_wait_for_completion(&data->completion);
    data->done = 1;
    return 0;
}

void osal_completion_test(void)
{
    osal_completion completion;
    wait_data wait_test;
    osal_task *task;
    const char *failed_tests[8] = {0};
    int failed_index = 0;
    int retry;

    completion.completion = NULL;
    osal_test_log("Testing osal_completion interfaces...\n");

    if (osal_completion_init(&completion) != OSAL_SUCCESS) {
        failed_tests[failed_index++] = "osal_completion_init";
    }

    if (osal_wait_for_completion_timeout(
            &completion, osal_msecs_to_jiffies(20)) != 0) {
        failed_tests[failed_index++] = "empty completion timeout";
    }

    osal_complete(&completion);
    if (osal_wait_for_completion_timeout(
            &completion, osal_msecs_to_jiffies(100)) == 0) {
        failed_tests[failed_index++] = "completed completion timeout";
    }

    osal_complete_all(&completion);
    if (osal_wait_for_completion_timeout(
            &completion, osal_msecs_to_jiffies(100)) == 0) {
        failed_tests[failed_index++] = "complete_all durability";
    }
    if (osal_wait_for_completion_timeout(
            &completion, osal_msecs_to_jiffies(100)) == 0) {
        failed_tests[failed_index++] = "complete_all second waiter";
    }

    osal_completion_reinit(&completion);
    if (osal_wait_for_completion_timeout(
            &completion, osal_msecs_to_jiffies(20)) != 0) {
        failed_tests[failed_index++] = "reinit after complete_all";
    }

    osal_complete(&completion);
    osal_completion_reinit(&completion);
    if (osal_wait_for_completion_timeout(
            &completion, osal_msecs_to_jiffies(20)) != 0) {
        failed_tests[failed_index++] = "reinit after complete";
    }

    wait_test.started = 0;
    wait_test.done = 0;
    wait_test.completion.completion = NULL;
    if (osal_completion_init(&wait_test.completion) != OSAL_SUCCESS) {
        failed_tests[failed_index++] = "blocked wait completion_init";
    } else {
        task = osal_kthread_create(blocked_wait_entry, &wait_test,
                                   "osal_completion_wait", STACK_SIZE);
        if (task == NULL) {
            failed_tests[failed_index++] = "blocked wait thread";
        } else {
            for (retry = 0; retry < 100 && !wait_test.started; retry++) {
                msleep(1);
            }
            if (!wait_test.started) {
                failed_tests[failed_index++] = "blocked wait start";
            }

            osal_complete(&wait_test.completion);
            for (retry = 0; retry < 100 && !wait_test.done; retry++) {
                msleep(1);
            }
            if (!wait_test.done) {
                failed_tests[failed_index++] = "blocked wait wakeup";
            }
            osal_kthread_destroy(task, 0);
        }
        osal_complete_destory(&wait_test.completion);
    }

    osal_complete_destory(&completion);

    if (failed_index == 0) {
        osal_test_log("[success] All completion tests passed\n");
    } else {
        osal_test_log("[failed] %d completion tests failed:\n", failed_index);
        for (retry = 0; retry < failed_index; retry++) {
            osal_test_log("  - %s\n", failed_tests[retry]);
        }
    }
}
OSAL_CMD_EXPORT(osal_completion_test, "Test completion operations");

#define THREAD_COUNT 4

static int multi_completion_entry(void *arg)
{
    osal_completion *completion = arg;

    msleep(10);
    osal_complete(completion);
    return 0;
}

void osal_completion_multi_test(void)
{
    osal_completion completions[THREAD_COUNT];
    osal_task *tasks[THREAD_COUNT];
    char name[32];
    int failed_index = 0;
    int created = 0;
    int i;

    for (i = 0; i < THREAD_COUNT; i++) {
        completions[i].completion = NULL;
    }

    for (i = 0; i < THREAD_COUNT; i++) {
        if (osal_completion_init(&completions[i]) != OSAL_SUCCESS) {
            failed_index++;
            break;
        }

        (void)snprintf(name, sizeof(name), "osal_cmpl_%d", i);
        tasks[i] = osal_kthread_create(multi_completion_entry,
                                       &completions[i], name, STACK_SIZE);
        if (tasks[i] == NULL) {
            failed_index++;
            break;
        }
        created++;
    }

    if (failed_index == 0) {
        for (i = 0; i < THREAD_COUNT; i++) {
            osal_wait_for_completion(&completions[i]);
        }
    }

    for (i = 0; i < THREAD_COUNT; i++) {
        if (completions[i].completion != NULL) {
            osal_complete_destory(&completions[i]);
        }
    }
    for (i = 0; i < created; i++) {
        osal_kthread_destroy(tasks[i], 0);
    }

    if (failed_index == 0) {
        osal_test_log("[success] All multi-completion tests passed\n");
    } else {
        osal_test_log("[failed] Multi-completion test failed\n");
    }
}
OSAL_CMD_EXPORT(osal_completion_multi_test, "Test multi completion operations");
