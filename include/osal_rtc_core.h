#ifndef OSAL_RTC_CORE_H
#define OSAL_RTC_CORE_H

#include <stdbool.h>
#include "osal.h"

#if defined(OSAL_BACKEND_LINUX)
#include <linux/math64.h>
#endif

#define OSAL_RTC_INT_MIN (-2147483647LL - 1LL)
#define OSAL_RTC_INT_MAX 2147483647LL

#if defined(OSAL_BACKEND_LINUX)
static inline long long osal_rtc_div_s64(long long dividend, long long divisor)
{
    return div64_s64(dividend, divisor);
}

static inline unsigned long long osal_rtc_div_u64(
    unsigned long long dividend, unsigned long long divisor)
{
    return div64_u64(dividend, divisor);
}

static inline unsigned long long osal_rtc_mod_u64(
    unsigned long long dividend, unsigned long long divisor)
{
    unsigned long long remainder;

    div64_u64_rem(dividend, divisor, &remainder);
    return remainder;
}
#else
static inline long long osal_rtc_div_s64(long long dividend, long long divisor)
{
    return dividend / divisor;
}

static inline unsigned long long osal_rtc_div_u64(
    unsigned long long dividend, unsigned long long divisor)
{
    return dividend / divisor;
}

static inline unsigned long long osal_rtc_mod_u64(
    unsigned long long dividend, unsigned long long divisor)
{
    return dividend % divisor;
}
#endif

static inline bool osal_rtc_is_leap_year(long long year)
{
    return (year == osal_rtc_div_s64(year, 4) * 4 &&
            year != osal_rtc_div_s64(year, 100) * 100) ||
           year == osal_rtc_div_s64(year, 400) * 400;
}

static inline int osal_rtc_days_in_month(int month, long long year)
{
    static const int days[12] = {
        31, 28, 31, 30, 31, 30, 31, 31, 30, 31, 30, 31
    };

    if (month == 1 && osal_rtc_is_leap_year(year)) {
        return 29;
    }
    return days[month];
}

static inline long long osal_rtc_days_from_civil(long long year, int month,
                                                 int day)
{
    long long y = year;
    int civil_month = month + 1;
    long long era;
    long long year_of_era;
    long long day_of_year;
    long long day_of_era;

    y -= civil_month <= 2;
    era = osal_rtc_div_s64(y >= 0 ? y : y - 399, 400);
    year_of_era = y - era * 400;
    day_of_year = osal_rtc_div_s64(
        153 * (civil_month + (civil_month > 2 ? -3 : 9)) + 2, 5) + day - 1;
    day_of_era = year_of_era * 365 + osal_rtc_div_s64(year_of_era, 4) -
                 osal_rtc_div_s64(year_of_era, 100) + day_of_year;

    return era * 146097 + day_of_era - 719468;
}

static inline bool osal_rtc_civil_from_days(long long days, long long *year,
                                            int *month, int *day)
{
    long long z = days + 719468;
    long long era;
    long long day_of_era;
    long long year_of_era;
    long long y;
    long long day_of_year;
    long long mp;

    era = osal_rtc_div_s64(z >= 0 ? z : z - 146096, 146097);
    day_of_era = z - era * 146097;
    year_of_era = osal_rtc_div_s64(
        day_of_era - osal_rtc_div_s64(day_of_era, 1460) +
        osal_rtc_div_s64(day_of_era, 36524) -
        osal_rtc_div_s64(day_of_era, 146096), 365);
    y = year_of_era + era * 400;
    day_of_year = day_of_era -
                  (365 * year_of_era + osal_rtc_div_s64(year_of_era, 4) -
                   osal_rtc_div_s64(year_of_era, 100));
    mp = osal_rtc_div_s64(5 * day_of_year + 2, 153);
    *day = (int)(day_of_year - osal_rtc_div_s64(153 * mp + 2, 5) + 1);
    *month = (int)(mp + (mp < 10 ? 3 : -9) - 1);
    *year = y + (*month + 1 <= 2);

    return *year - 1900 >= OSAL_RTC_INT_MIN &&
           *year - 1900 <= OSAL_RTC_INT_MAX;
}

static inline bool osal_rtc_time_to_fields(unsigned long time,
                                           osal_rtc_time *tm)
{
    unsigned long long days = osal_rtc_div_u64(time, 86400ULL);
    unsigned int seconds = (unsigned int)osal_rtc_mod_u64(time, 86400ULL);
    long long year;
    int month;
    int day;

    if (!osal_rtc_civil_from_days((long long)days, &year, &month, &day)) {
        return false;
    }

    tm->tm_sec = (int)(seconds % 60);
    tm->tm_min = (int)((seconds / 60) % 60);
    tm->tm_hour = (int)(seconds / 3600);
    tm->tm_mday = day;
    tm->tm_mon = month;
    tm->tm_year = (int)(year - 1900);
    tm->tm_wday = (int)osal_rtc_mod_u64(days + 4, 7);
    tm->tm_yday = (int)(days - osal_rtc_days_from_civil(year, 0, 1));
    tm->tm_isdst = 0;
    return true;
}

static inline unsigned long long osal_rtc_fields_to_time(const osal_rtc_time *tm)
{
    long long year = (long long)tm->tm_year + 1900;
    long long days = osal_rtc_days_from_civil(year, tm->tm_mon, tm->tm_mday);

    return (unsigned long long)days * 86400ULL + tm->tm_hour * 3600ULL +
           tm->tm_min * 60ULL + tm->tm_sec;
}

static inline bool osal_rtc_fields_valid(const osal_rtc_time *tm)
{
    long long year;

    if (tm->tm_year < 70 || tm->tm_year > OSAL_RTC_INT_MAX - 1900 ||
        (unsigned int)tm->tm_mon >= 12 || tm->tm_mday < 1 ||
        (unsigned int)tm->tm_hour >= 24 || (unsigned int)tm->tm_min >= 60 ||
        (unsigned int)tm->tm_sec >= 60) {
        return false;
    }

    year = (long long)tm->tm_year + 1900;
    return tm->tm_mday <= osal_rtc_days_in_month(tm->tm_mon, year);
}

#endif /* OSAL_RTC_CORE_H */
