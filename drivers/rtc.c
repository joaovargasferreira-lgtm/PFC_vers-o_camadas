#include "rtc.h"
#include <sys/time.h>
#include <time.h>
#include <stdio.h>

void rtc_set_time(time_t t)
{
    struct timeval now = {
        .tv_sec = t,
        .tv_usec = 0
    };

    settimeofday(&now, NULL);
}

time_t rtc_get_time(void)
{
    time_t now;
    time(&now);
    return now;
}

void print_current_time(void)
{
    time_t now = rtc_get_time();

    struct tm timeinfo;
    localtime_r(&now, &timeinfo);

    char buffer[64];
    strftime(buffer, sizeof(buffer), "%d/%m/%Y %H:%M:%S", &timeinfo);

    printf("Hora atual: %s\n", buffer);
}