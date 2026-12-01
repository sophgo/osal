#include <osal_test.h>

#define TEST_NUMS 24

static int hrtimer_counter;
static int timer_counter;

static osal_hrtimer_restart hrtimer_callback(void *parameter)
{
	(void)parameter;

	hrtimer_counter++;
	osal_test_log("High-resolution timer callback, counter = %d\n",
		      hrtimer_counter);
	return OSAL_HRTIMER_NORESTART;
}

static void timer_callback(unsigned long data)
{
	(void)data;

	timer_counter++;
	osal_test_log("Timer callback, counter = %d\n", timer_counter);
}

static void timer_test_fail(const char *failed_tests[], int *failed_index,
			    const char *name)
{
	failed_tests[(*failed_index)++] = name;
	osal_test_log("[failed] %s\n", name);
}

void osal_timer_test(void)
{
	osal_hrtimer hrtimer;
	osal_timer timer;
	osal_timer inactive_timer;
	osal_timer sync_timer;
	osal_timeval timeval;
	const char *failed_tests[TEST_NUMS] = {0};
	int failed_index = 0;
	unsigned long long start_time;
	unsigned long long tick_time;
	u64 native_hz;
	u64 expected_ticks;
	u64 expected_ms;

	hrtimer_counter = 0;
	timer_counter = 0;
	osal_test_log("Starting osal_timer test...\n");

	hrtimer.timer = NULL;
	hrtimer.handler = hrtimer_callback;
	hrtimer.interval = 100;

	if (osal_hrtimer_create(&hrtimer) != OSAL_SUCCESS) {
		timer_test_fail(failed_tests, &failed_index,
				"osal_hrtimer_create");
		goto timer_test_done;
	}
	if (osal_hrtimer_start(&hrtimer) != OSAL_SUCCESS) {
		timer_test_fail(failed_tests, &failed_index,
				"osal_hrtimer_start");
		goto destroy_hrtimer;
	}

	msleep(500);
	if (osal_hrtimer_destroy(&hrtimer) != OSAL_SUCCESS) {
		timer_test_fail(failed_tests, &failed_index,
				"osal_hrtimer_destroy");
	} else {
		hrtimer.timer = NULL;
	}
	if (hrtimer_counter <= 0) {
		timer_test_fail(failed_tests, &failed_index,
				"hrtimer_callback execution");
	}

	timer.timer = NULL;
	timer.handler = timer_callback;
	timer.data = (unsigned long)&timer;
	timer.interval = 100;
	if (osal_timer_init(&timer) != OSAL_SUCCESS) {
		timer_test_fail(failed_tests, &failed_index, "osal_timer_init");
		goto timer_test_done;
	}
	if (osal_timer_mod(&timer, 200) != OSAL_SUCCESS) {
		timer_test_fail(failed_tests, &failed_index, "osal_timer_mod");
	}
	if (osal_timer_start(&timer) != OSAL_SUCCESS) {
		timer_test_fail(failed_tests, &failed_index, "osal_timer_start");
		goto destroy_timer;
	}

	msleep(500);
	if (osal_timer_stop(&timer) != 1) {
		timer_test_fail(failed_tests, &failed_index,
				"active osal_timer_stop");
	}
	if (osal_timer_stop(&timer) != 0) {
		timer_test_fail(failed_tests, &failed_index,
				"inactive osal_timer_stop");
	}
	if (osal_timer_destroy(&timer) != OSAL_SUCCESS) {
		timer_test_fail(failed_tests, &failed_index,
				"osal_timer_destroy");
	} else {
		timer.timer = NULL;
	}
	if (timer_counter <= 0) {
		timer_test_fail(failed_tests, &failed_index,
				"timer_callback execution");
	}

	inactive_timer.timer = NULL;
	inactive_timer.handler = timer_callback;
	inactive_timer.data = 0;
	inactive_timer.interval = 100;
	if (osal_timer_init(&inactive_timer) != OSAL_SUCCESS) {
		timer_test_fail(failed_tests, &failed_index, "osal_timer_init");
		goto test_time;
	}
	if (osal_timer_stop(&inactive_timer) != 0) {
		timer_test_fail(failed_tests, &failed_index,
				"inactive osal_timer_stop");
	}
	if (osal_timer_destroy_sync(&inactive_timer) != OSAL_SUCCESS) {
		timer_test_fail(failed_tests, &failed_index,
				"osal_timer_destroy_sync");
	} else {
		inactive_timer.timer = NULL;
	}
	goto test_time;

destroy_timer:
	(void)osal_timer_destroy(&timer);
	goto timer_test_done;

destroy_hrtimer:
	(void)osal_hrtimer_destroy(&hrtimer);
	goto timer_test_done;

test_time:
	sync_timer.timer = NULL;
	sync_timer.handler = timer_callback;
	sync_timer.data = 0;
	sync_timer.interval = 100;
	if (osal_timer_init(&sync_timer) != OSAL_SUCCESS) {
		timer_test_fail(failed_tests, &failed_index, "osal_timer_init");
		goto conversion;
	}
	if (osal_timer_start(&sync_timer) != OSAL_SUCCESS) {
		timer_test_fail(failed_tests, &failed_index, "osal_timer_start");
	}
	msleep(200);
	if (osal_timer_stop(&sync_timer) != 1) {
		timer_test_fail(failed_tests, &failed_index,
				"active osal_timer_stop");
	}
	if (osal_timer_destroy_sync(&sync_timer) != OSAL_SUCCESS) {
		timer_test_fail(failed_tests, &failed_index,
				"osal_timer_destroy_sync");
	} else {
		sync_timer.timer = NULL;
	}

conversion:
	start_time = osal_sched_clock();
	msleep(10);
	tick_time = osal_sched_clock();
	if (tick_time < start_time) {
		timer_test_fail(failed_tests, &failed_index, "osal_sched_clock");
	}
	tick_time = osal_get_jiffies();
	if (tick_time == 0ULL) {
		timer_test_fail(failed_tests, &failed_index, "osal_get_jiffies");
	}

	native_hz = OSAL_NATIVE_TICK_HZ();
	if (native_hz == 0ULL) {
		timer_test_fail(failed_tests, &failed_index, "native tick rate");
		goto timer_test_done;
	}

	expected_ticks = (3000ULL * native_hz + 999ULL) / 1000ULL;
	if ((u64)osal_msecs_to_jiffies(3000) != expected_ticks) {
		timer_test_fail(failed_tests, &failed_index,
				"osal_msecs_to_jiffies");
	}

	expected_ms = 3000ULL * 1000ULL / native_hz;
	if (expected_ms <= 4294967295ULL &&
	    (u64)osal_jiffies_to_msecs(3000) != expected_ms) {
		timer_test_fail(failed_tests, &failed_index,
				"osal_jiffies_to_msecs");
	}

	osal_gettimeofday(&timeval);
	osal_test_log("tv_sec = %ld, tv_usec = %ld\n", timeval.tv_sec,
		      timeval.tv_usec);
	if (timeval.tv_usec < 0 || timeval.tv_usec >= 1000000) {
		timer_test_fail(failed_tests, &failed_index,
				"osal_gettimeofday");
	}

timer_test_done:
	osal_test_log("Timer counter = %d\n", timer_counter);
	if (failed_index == 0) {
		osal_test_log("[success] All timer tests passed\n");
	} else {
		osal_test_log("[failed] %d/%d tests failed:\n", failed_index,
			      TEST_NUMS);
		for (int i = 0; i < failed_index; i++) {
			osal_test_log("  - %s\n", failed_tests[i]);
		}
	}

	osal_test_log("osal_timer test completed.\n");
}

OSAL_CMD_EXPORT(osal_timer_test, "Test timer operations");
