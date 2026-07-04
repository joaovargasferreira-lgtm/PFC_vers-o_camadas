#ifndef RTC_H
#define RTC_H

#include <time.h>

void rtc_set_time(time_t t);
time_t rtc_get_time(void);
void print_current_time(void);

#endif