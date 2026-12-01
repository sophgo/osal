# OSAL Tri-Kernel Compatibility Contract

This OSAL supports Linux kernel (`src/linux/kernel`), AliOS/Rhino
(`src/alios`), and RT-Thread (`src/rtt`). Linux kernel behavior is the
semantic baseline. When an RTOS cannot provide the same behavior, the backend
returns `-OSAL_ENOSYS` instead of reporting a fake success.

## Backend Selection

Build systems should define exactly one backend identifier before including
`osal.h`: `OSAL_BACKEND_LINUX`, `OSAL_BACKEND_ALIOS`, or `OSAL_BACKEND_RTT`.
For existing SDKs, `__KERNEL__` selects Linux and `CONFIG_KERNEL_RHINO` or
`CONFIG_KERNEL_RTT` select the RTOS backend automatically.

## Global Rules

Common status APIs return `OSAL_SUCCESS` (`0`) on success and a negative
`OSAL_E*` value on failure. Backends must not leak native positive RTOS error
codes through these APIs.

Linux-compatible predicate APIs keep the Linux convention:

- `osal_sem_trydown`: `0` acquired, `1` not acquired.
- `osal_mutex_trylock`: `1` acquired, `0` not acquired.
- `osal_timer_stop`: `1` pending timer was deactivated, `0` already inactive,
  negative `OSAL_E*` for invalid input.
- Wait/completion timeouts: `0` timed out, positive remaining OSAL jiffies if
  satisfied, negative `OSAL_ERESTARTSYS` if interrupted.

`OSAL_TIMEOUT_INFINITE` is the only infinite-wait sentinel accepted by the
millisecond wait wrappers and completion timeout wrapper. Finite values are
always converted and never collapse to a native wait-forever value. When an
infinite wait succeeds, timeout wrappers return `OSAL_TIMEOUT_INFINITE`;
non-timeout wait APIs return `OSAL_SUCCESS`.

One OSAL jiffy is one native backend tick. Consequently, numeric jiffies are
not portable between builds with different tick rates. Use
`osal_msecs_to_jiffies()` and `osal_jiffies_to_msecs()` at boundaries.

API-specific units are:

- Millisecond input: `osal_wait_timeout_*`, `osal_mutex_lock_timeout`, timer
  and hrtimer intervals, and sleep/delay APIs.
- OSAL jiffy input: `osal_sem_down_timeout`,
  `osal_wait_for_completion_timeout`, and `osal_delayedwork_schedule`.
- Nanosecond output: `osal_sched_clock()`.
- Microsecond output: `osal_timeval.tv_usec`.

A null wait-queue condition function means "condition always true", matching the
Linux backend. Work, delayed-work, and timer destruction must not free an
object while its callback can still execute.

## Capability Matrix

| Family | Linux | AliOS | RT-Thread | Contract |
|---|---:|---:|---:|---|
| atomic/barrier/bitmap/math/string/list | Y | Y | Y | Same input, output, and overflow behavior. |
| memory and address mapping | Y | Partial | Partial | Allocation is common; mapping policy is platform-specific. |
| interrupt/tasklet | Y | Y | Y | Linux request/free/enable semantics; kill is synchronized. |
| task/kthread | Y | Y | Y | Priority values remain backend-specific; stop/exit is synchronized. |
| mutex | Y | Y | Y | Sleep mutex, owner unlock, non-recursive. |
| semaphore | Y | Y | Y | Counting semaphore; trylock returns 0/1 like Linux. |
| spinlock | Y | Y | Y | Scheduler/interrupt state is preserved across lock/unlock. |
| rwlock | Y | Y | Y | Shared readers, exclusive writer. |
| wait queue | Y | Y | Y | Check condition before sleep and after wakeup. |
| completion | Y | Y | Y | Counted singles and durable complete-all. |
| timer | Y | Y | Y | Interval is milliseconds; callback gets an opaque timer token. |
| hrtimer | Y | Y | Y | Callback return controls rearm. |
| workqueue | Y | Y | Y | Same work queues once; flush waits. |
| delayed work | Y | Y | Y | Delay is OSAL jiffies; cancel is synchronous. |
| cache | Y | Y | Y | Range writeback/invalidate. |
| RTC | Y | Partial | Y | Same civil-calendar representation; board time source varies. |
| procfs/debugfs | Y | N | Partial | RTOS variants are debug extensions. |
| char device/fasync/mmap | Y | N | N | Linux process-bound extension. |
| ION/SMC/UEVENT | Y | Partial | Partial | Linux ION is full; RTOS provides contiguous allocation only. |
| event/message queue | N | N | N | FreeRTOS-only legacy; not tri-kernel API. |

`Y` means required by this contract. `Partial` means a subset is available;
check `OSAL_CAP_FULL`, `OSAL_CAP_PARTIAL`, and `OSAL_CAP_UNAVAILABLE` in
`include/osal_compat.h` before relying on it. Unsupported platform extensions
return `OSAL_ENOSYS`.

## Backend-Specific Semantics

AliOS and RT-Thread char-device registration returns `OSAL_ENOSYS`; VFS or
board registration must be handled outside this common API. AliOS time getters
using `aos_now()` expose monotonic time and must not be treated as Linux
wall-clock/RTC time.

RTOS workqueues are per-OSAL-object queues, not aliases of the Linux global
system workqueue. RT-Thread procfs is a debug command extension, not Linux
procfs semantics. RT-Thread GPIO port/mask operations return `OSAL_ENOSYS`
unless a board provides an explicit mapping; its deinit clears only the local
handle.

AliOS timers and delayed work accept finite signed milliseconds/ticks at the
native boundary. Intervals that cannot be represented return `OSAL_EOVERFLOW`
where the public API has an error return; they are never silently converted to
forever. RT-Thread tick conversions likewise reject unrepresentable finite
ranges. Long finite waits are internally split into bounded chunks at absolute
deadlines so wakeups remain within the requested deadline.

CPU affinity and Linux pid/tgid/tid identity are not generally representable on
the RTOS builds. The CV190x AliOS build is uniprocessor, so task affinity to
CPU 0 is a no-op and other masks are reported as unsupported; IRQ affinity
returns `OSAL_ENOSYS`. Process identity APIs return `OSAL_ENOSYS` rather than
inventing stable IDs.

RTC helpers use Linux `struct rtc_time` representation: `tm_year` is years
since 1900, `tm_mon` is zero-based January, and `tm_yday` is zero-based.
Backends use the same deterministic civil-calendar conversion rather than libc
`gmtime()`/`timegm()` behavior.

Linux timer expiration uses the kernel's normal round-up conversion from
milliseconds to native jiffies and does not subtract one jiffy. Linux RTC
helpers use the shared deterministic conversion and do not depend on
`CONFIG_RTC_LIB`.

Tasklets are softirq context on Linux. AliOS and RT-Thread approximate that
deferred-bottom-half behavior with worker context, so handlers must not assume
hard-IRQ context on those backends. `osal_tasklet_kill()` cancels a pending
callback and waits for an executing callback before freeing OSAL state.
`osal_tasklet_update()` applies the same synchronization and then reinitializes
the callback with the current public handler and data.

## Core API Semantics

`osal_sem_init()` creates a counting semaphore. `osal_sem_binary_sem_init()`
accepts only zero or one. `osal_sem_down()` blocks forever.
`osal_sem_down_interruptible()` returns `OSAL_EINTR` when interrupted.
`osal_sem_down_timeout()` accepts OSAL jiffies and follows Linux
`down_timeout()`: success is `0`, timeout is `-OSAL_ETIMEDOUT`, and other
failures are negative `OSAL_E*` values.

`osal_mutex_lock()` blocks forever. Its timeout extension takes milliseconds.
Trylock returns `1` on acquisition and `0` on contention. A mutex is released
by its owning task.

`osal_complete()` releases one completion unit. `osal_complete_all()` makes the
completion permanently done until reinit: all current and future waiters are
released. Completion timeout input is OSAL jiffies and success returns the
remaining jiffies, at least one.

Wait-queue timeout input is milliseconds because it is an OSAL convenience API;
timeout output is OSAL jiffies, matching Linux wait-event macros. Wakeups are
advisory and conditions are checked before sleeping.

Timer and hrtimer intervals are milliseconds. Timer callbacks receive an opaque
backend token; `osal_timer_get_private_data(token)` retrieves public
`timer->data`. An hrtimer callback returning `OSAL_HRTIMER_RESTART` causes the
backend to rearm using the current public interval.

`osal_timer_stop()` follows Linux `del_timer()`: `1` means an active timer was
deactivated and `0` means it was already inactive. Normal and synchronized
timer destruction both prevent wrapper memory from being freed while a callback
can still execute. Synchronized destruction also proves that previously queued
native stop/delete commands have run.

Scheduling delayed work while its handler is running preserves the new queued
instance, matching `schedule_delayed_work()`. RTOS backends that cannot requeue
a currently executing native work item defer the requeue through a later work
item. `osal_delayedwork_cancel_sync()` deactivates the timer, cancels pending
work, and waits for the handler and any already-requested rerun to finish.

Scheduling already queued normal work does not queue it twice and reports
success. Flush waits for the latest queued instance. Destroy cancels pending
work and waits for an executing handler.

## Backend Notes

Linux preserves native remaining-jiffie returns and converts only OSAL
millisecond wrapper inputs to jiffies. It cancels native work before freeing
wrapper state.

AliOS converts OSAL jiffies at the Rhino boundary, implements completion and
rwlock over mutex/semaphore primitives, uses `aos_now()` for nanoseconds and
`aos_get_hz()` for conversion, and returns `OSAL_ENOSYS` for unsupported
process-facing facilities.

RT-Thread uses checked 64-bit millisecond-to-tick conversion, tick arithmetic
for remaining jiffies, never passes milliseconds directly to tick APIs, and
returns `OSAL_ENOSYS` for unsupported CPU/process facilities.

Every backend change needs symbol coverage, backend compilation, and focused
synchronization/timeout tests. Tests must not assume a fixed Linux `HZ`.
