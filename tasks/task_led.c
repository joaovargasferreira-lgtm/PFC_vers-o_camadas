#include "task_led.h"
#include "esp_log.h"
#include "led.h"

// Task do LED
static void led_task(void *pvParameters)
{
    led_init();

    while (1) {}
}

void task_led_start(void)
{
    xTaskCreate(
        led_task,
        "led_task",
        2048,
        NULL,
        5,
        NULL
    );
}