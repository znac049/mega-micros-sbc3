/* 
MIT License

Copyright (c) 2026 Bob Green

Permission is hereby granted, free of charge, to any person obtaining a copy
of this software and associated documentation files (the "Software"), to deal
in the Software without restriction, including without limitation the rights
to use, copy, modify, merge, publish, distribute, sublicense, and/or sell
copies of the Software, and to permit persons to whom the Software is
furnished to do so, subject to the following conditions:

The above copyright notice and this permission notice shall be included in all
copies or substantial portions of the Software.

THE SOFTWARE IS PROVIDED "AS IS", WITHOUT WARRANTY OF ANY KIND, EXPRESS OR
IMPLIED, INCLUDING BUT NOT LIMITED TO THE WARRANTIES OF MERCHANTABILITY,
FITNESS FOR A PARTICULAR PURPOSE AND NONINFRINGEMENT. IN NO EVENT SHALL THE
AUTHORS OR COPYRIGHT HOLDERS BE LIABLE FOR ANY CLAIM, DAMAGES OR OTHER
LIABILITY, WHETHER IN AN ACTION OF CONTRACT, TORT OR OTHERWISE, ARISING FROM,
OUT OF OR IN CONNECTION WITH THE SOFTWARE OR THE USE OR OTHER DEALINGS IN THE
SOFTWARE.
*/

#include <stdio.h>
#include <time.h>

#define SECONDS_IN_DAY 86400
#define SECONDS_IN_HOUR 3600
#define SECONDS_IN_MINUTE 60

static struct tm gm_tm;

static const int days_in_month[2][12] = {
    {31, 28, 31, 30, 31, 30, 31, 31, 30, 31, 30, 31},
    {31, 29, 31, 30, 31, 30, 31, 31, 30, 31, 30, 31}
};

static inline int is_leap_year(int year) {
    return (((year % 4 == 0) && (year % 100!= 0)) || (year%400 == 0))?1:0;
}

struct tm *gmtime_r(const time_t *timep, struct tm *result) {
    time_t src = *timep;
    long n_days = (long)(src / SECONDS_IN_DAY);     // num days since Jan 1 1970
    long tod_secs = (long)(src % SECONDS_IN_DAY);
    int year = 1970;
    int month = 0;
    int leap;

    // Times before 1970 count back from the day before
    if (tod_secs < 0) {
        tod_secs += SECONDS_IN_DAY;
        n_days--;
    }

    result->tm_wday = (int)(((n_days % 7) + 11) % 7);     // 1 Jan 1970 was a Thursday

    while (n_days < 0) {
        year--;
        n_days += is_leap_year(year)?366:365;
    }

    while (n_days >= (is_leap_year(year)?366:365)) {
        n_days -= is_leap_year(year)?366:365;
        year++;
    }

    result->tm_yday = (int)n_days;

    leap = is_leap_year(year);
    while (n_days >= days_in_month[leap][month]) {
        n_days -= days_in_month[leap][month];
        month++;
    }

    result->tm_mon = month;
    result->tm_mday = (int)n_days + 1;
    result->tm_year = year - 1900;

    result->tm_hour = (int)(tod_secs / SECONDS_IN_HOUR);
    result->tm_min = (int)((tod_secs % SECONDS_IN_HOUR) / SECONDS_IN_MINUTE);
    result->tm_sec = (int)(tod_secs % SECONDS_IN_MINUTE);

    result->tm_isdst = 0;

    return result;
}

struct tm *gmtime(const time_t *timep) {
    return gmtime_r(timep, &gm_tm);
}

