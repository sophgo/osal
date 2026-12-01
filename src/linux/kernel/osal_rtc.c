#include <linux/module.h>
#include "osal.h"
#include "osal_inner.h"
#include "osal_rtc_core.h"

void osal_rtc_time_to_tm(unsigned long time, osal_rtc_time *tm)
{
    if (tm == NULL) {
        osal_log("parameter invalid! caller: %p\n", __builtin_return_address(0));
        return;
    }

    if (!osal_rtc_time_to_fields(time, tm)) {
        osal_log("timestamp is outside representable rtc_time range\n");
    }
}
EXPORT_SYMBOL(osal_rtc_time_to_tm);

void osal_rtc_tm_to_time(const osal_rtc_time *tm, unsigned long *time)
{
    if (tm == NULL || time == NULL) {
        osal_log("parameter invalid! caller: %p\n", __builtin_return_address(0));
        return;
    }

    *time = (unsigned long)osal_rtc_fields_to_time(tm);
}
EXPORT_SYMBOL(osal_rtc_tm_to_time);

int osal_rtc_valid_tm(const osal_rtc_time *tm)
{
    if (tm == NULL || !osal_rtc_fields_valid(tm)) {
        return OSAL_FAILURE;
    }

    return OSAL_SUCCESS;
}
EXPORT_SYMBOL(osal_rtc_valid_tm);
