#include <osal_test.h>

static volatile int condition_flag;

static int wait_condition(const void *arg)
{
    const volatile int *flag = arg;

    return *flag != 0;
}

void osal_wait_test(void)
{
    osal_wait wait;
    const char *failed_tests[8] = {0};
    int failed_index = 0;
    int result;

    wait.wait = NULL;
    osal_test_log("Starting osal_wait test...\n");

    if (osal_wait_init(&wait) != OSAL_SUCCESS) {
        osal_test_log("[failed] osal_wait_init\n");
        return;
    }

    condition_flag = 0;
    result = osal_wait_timeout_interruptible(
        &wait, wait_condition, (const void *)&condition_flag, 20);
    if (result != 0) {
        failed_tests[failed_index++] = "timeout interruptible false condition";
    }

    result = osal_wait_timeout_uninterruptible(
        &wait, wait_condition, (const void *)&condition_flag, 20);
    if (result != 0) {
        failed_tests[failed_index++] = "timeout uninterruptible false condition";
    }

    condition_flag = 1;
    result = osal_wait_interruptible(&wait, wait_condition,
                                     (const void *)&condition_flag);
    if (result != OSAL_SUCCESS) {
        failed_tests[failed_index++] = "interruptible satisfied condition";
    }

    result = osal_wait_uninterruptible(&wait, wait_condition,
                                       (const void *)&condition_flag);
    if (result != OSAL_SUCCESS) {
        failed_tests[failed_index++] = "uninterruptible satisfied condition";
    }

    result = osal_wait_timeout_interruptible(
        &wait, wait_condition, (const void *)&condition_flag, 100);
    if (result <= 0 || (unsigned long)result > osal_msecs_to_jiffies(100)) {
        failed_tests[failed_index++] = "timeout interruptible satisfied condition";
    }

    result = osal_wait_timeout_uninterruptible(
        &wait, wait_condition, (const void *)&condition_flag, 100);
    if (result <= 0 || (unsigned long)result > osal_msecs_to_jiffies(100)) {
        failed_tests[failed_index++] = "timeout uninterruptible satisfied condition";
    }

    condition_flag = 0;
    osal_wait_wakeup(&wait);
    osal_wait_wakeup_interruptible(&wait);

    osal_wait_destroy(&wait);

    if (failed_index == 0) {
        osal_test_log("[success] All wait tests passed\n");
    } else {
        osal_test_log("[failed] %d wait tests failed:\n", failed_index);
        for (result = 0; result < failed_index; result++) {
            osal_test_log("  - %s\n", failed_tests[result]);
        }
    }

    osal_test_log("osal_wait test completed.\n");
}
OSAL_CMD_EXPORT(osal_wait_test, "Test wait operations");
