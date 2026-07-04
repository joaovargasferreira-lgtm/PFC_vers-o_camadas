#include "task_alarm.h"

#include "freertos/FreeRTOS.h"
#include "freertos/task.h"

#include "esp_log.h"

#include "alarm.h"

static const char *TAG = "TASK_ALARM";

static void alarm_task(void *pvParameters)
{
    alarm_init();

    while (1)
    {
    }
}

void task_alarm_start(void)
{
    xTaskCreate(
        alarm_task,
        "alarm_task",
        2048,
        NULL,
        5,
        NULL
    );
}