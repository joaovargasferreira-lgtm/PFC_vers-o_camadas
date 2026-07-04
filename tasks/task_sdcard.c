#include "task_sdcard.h"
#include "esp_log.h"
#include "sdcard.h"

#include "system_state.h"
#include <time.h>
#include "freertos/FreeRTOS.h"
#include "freertos/task.h"

static void sdcard_task(void *pvParameters){
    if (sdcard_mount() == ESP_OK)
    {
        system_state_set_sd_ready(true);
    }

    while (1) {
        vTaskDelay(pdMS_TO_TICKS(100000));
    }
}


void task_sdcard_start(void){
    xTaskCreate(
        sdcard_task,
        "sdcard_task",
        2048,
        NULL,
        5,
        NULL
    );
}