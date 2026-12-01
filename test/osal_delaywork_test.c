#include <osal_test.h>

static int delayedwork_counter;
static int delayedwork_reschedule_requested;

void delayedwork_handler(osal_delayedwork *delayedwork)
{
	delayedwork_counter++;
	osal_test_log("Delayed work handler executed.\n");

	if (!delayedwork_reschedule_requested) {
		delayedwork_reschedule_requested = 1;
		(void)osal_delayedwork_schedule(delayedwork, 0);
	}
}

void osal_delaywork_test(void)
{
	osal_delayedwork work;
	int result;
	enum { TEST_NUMS = 5 };
	int total_tests = TEST_NUMS;  // total test nums
	int failed_index = 0;
	const char *failed_tests[TEST_NUMS] = {0};  // store names of failed tests
	memset(&work, 0, sizeof(work)); // zero the structure
	delayedwork_counter = 0;
	delayedwork_reschedule_requested = 0;

	osal_test_log("Testing osal_delayedwork interfaces...\n");

	// test osal_delayedwork_init
	osal_test_log("Testing osal_delayedwork_init...\n");
	result = osal_delayedwork_init(&work, delayedwork_handler);
	if (result != 0)
		failed_tests[failed_index++] = "osal_delayedwork_init";

	// test osal_delayedwork_schedule
	osal_test_log("Testing osal_delayedwork_schedule...\n");
	result = osal_delayedwork_schedule(&work, osal_msecs_to_jiffies(100));
	if (result != 0)
		failed_tests[failed_index++] = "osal_delayedwork_schedule";

	msleep(200);
	if (delayedwork_counter < 2)
		failed_tests[failed_index++] = "delayedwork reschedule while running";

	// test osal_delayedwork_cancel_sync
	osal_test_log("Testing osal_delayedwork_cancel_sync...\n");
	result = osal_delayedwork_schedule(&work, osal_msecs_to_jiffies(100));
	if (result == 0)
	{
		result = osal_delayedwork_cancel_sync(&work);
		if (result != 0)
			failed_tests[failed_index++] = "osal_delayedwork_cancel_sync";
	}
	else
	{
		failed_tests[failed_index++] = "osal_delayedwork_schedule(for cancel_sync)";
	}

	msleep(150);

	// test osal_delayedwork_destroy
	osal_test_log("Testing osal_delayedwork_destroy...\n");
	osal_delayedwork_destroy(&work);
	//osal_test_log("[success] osal_delayedwork_destroy\n");

	// output final test results
	if (failed_index == 0) {
		osal_test_log("[success] All delayedwork tests(init, schedule, cancel_sync, destroy) passed \n");
	} else {
		osal_test_log("[failed] %d/%d tests failed:\n", failed_index, total_tests);
		for (int i = 0; i < failed_index; i++) {
			osal_test_log("  - %s\n", failed_tests[i]);
		}
	}

	osal_test_log("osal_delayedwork test completed.\n");
}
OSAL_CMD_EXPORT(osal_delaywork_test, "Test delaywork operations");
