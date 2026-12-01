#ifndef OSAL_COMPAT_H
#define OSAL_COMPAT_H

/*
 * Semantic contract shared by the Linux, AliOS, and RT-Thread backends.
 * The build selects a backend; portable code may include this header first.
 */

#if defined(OSAL_BACKEND_LINUX)
#elif defined(OSAL_BACKEND_ALIOS)
#elif defined(OSAL_BACKEND_RTT)
#elif defined(CONFIG_KERNEL_RHINO)
#define OSAL_BACKEND_ALIOS 1
#elif defined(CONFIG_KERNEL_RTT)
#define OSAL_BACKEND_RTT 1
#elif defined(__KERNEL__)
#define OSAL_BACKEND_LINUX 1
#else
#define OSAL_BACKEND_UNSELECTED 1
#endif

#define OSAL_CAP_COMMON 1
#define OSAL_CAP_UNAVAILABLE 0
#define OSAL_CAP_FULL 1
#define OSAL_CAP_PARTIAL 2

#if defined(OSAL_BACKEND_LINUX)
#define OSAL_CAP_PROCFS 1
#define OSAL_CAP_CHARDEV 1
#define OSAL_CAP_FASYNC 1
#define OSAL_CAP_USER_MMAP 1
#define OSAL_CAP_UEVENT 1
#define OSAL_CAP_ION OSAL_CAP_FULL
#define OSAL_CAP_SMC 1
#elif defined(OSAL_BACKEND_ALIOS)
#define OSAL_CAP_PROCFS OSAL_CAP_UNAVAILABLE
#define OSAL_CAP_CHARDEV 0
#define OSAL_CAP_FASYNC 0
#define OSAL_CAP_USER_MMAP 0
#define OSAL_CAP_UEVENT 0
#define OSAL_CAP_ION OSAL_CAP_PARTIAL
#define OSAL_CAP_SMC 0
#elif defined(OSAL_BACKEND_RTT)
#define OSAL_CAP_PROCFS OSAL_CAP_PARTIAL
#define OSAL_CAP_CHARDEV 0
#define OSAL_CAP_FASYNC 0
#define OSAL_CAP_USER_MMAP 0
#define OSAL_CAP_UEVENT 0
#define OSAL_CAP_ION OSAL_CAP_PARTIAL
#define OSAL_CAP_SMC 0
#else
#define OSAL_CAP_PROCFS 0
#define OSAL_CAP_CHARDEV 0
#define OSAL_CAP_FASYNC 0
#define OSAL_CAP_USER_MMAP 0
#define OSAL_CAP_UEVENT 0
#define OSAL_CAP_ION 0
#define OSAL_CAP_SMC 0
#endif

/*
 * Preferred constants for Linux-compatible predicate and timeout results.
 * OSAL_SUCCESS/OSAL_FAILURE remain in osal.h for compatibility.
 */
#define OSAL_STATUS_ACQUIRED 0
#define OSAL_STATUS_NOT_ACQUIRED 1
#define OSAL_WAIT_COMPLETE_MIN_REMAINING 1

/*
 * Timeout policy:
 * - semaphore/completion/delayed-work timeouts are OSAL jiffies;
 * - wait-queue, mutex extension, timer, and sleep timeouts are milliseconds.
 * OSAL jiffies use the selected backend tick rate, exactly as Linux jiffies
 * use CONFIG_HZ.  Convert at every millisecond/jiffy boundary.
 */
#define OSAL_TIMEOUT_INFINITE ((unsigned long)-1L)

#if defined(OSAL_BACKEND_ALIOS)
#define OSAL_NATIVE_TICK_HZ() ((unsigned long)aos_get_hz())
#elif defined(OSAL_BACKEND_RTT)
#define OSAL_NATIVE_TICK_HZ() ((unsigned long)RT_TICK_PER_SECOND)
#elif defined(OSAL_BACKEND_LINUX)
#define OSAL_NATIVE_TICK_HZ() ((unsigned long)HZ)
#else
#define OSAL_NATIVE_TICK_HZ() 0UL
#endif

#define OSAL_CAP_SUPPORTED(cap) ((cap) == OSAL_CAP_FULL)
#define OSAL_CAP_PARTIALLY_SUPPORTED(cap) ((cap) == OSAL_CAP_PARTIAL)
#define OSAL_REQUIRE_CAP(cap) \
    (OSAL_CAP_SUPPORTED(cap) ? OSAL_SUCCESS : OSAL_ENOSYS)

#endif /* OSAL_COMPAT_H */
