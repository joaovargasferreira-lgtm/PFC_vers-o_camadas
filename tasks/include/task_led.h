#ifndef TASK_LED_H
#define TASK_LED_H

#include "freertos/FreeRTOS.h"
#include "freertos/task.h"
#include "driver/gpio.h"
#include <stdbool.h>

#ifdef __cplusplus
extern "C" {
#endif

void task_led_start(void);

#ifdef __cplusplus
}
#endif

#endif // TASK_LED_H