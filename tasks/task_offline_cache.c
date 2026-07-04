#include "task_offline_cache.h"
#include "esp_log.h"
#include "offline_cache.h"

#include "system_state.h"
#include <time.h>
#include "freertos/FreeRTOS.h"
#include "freertos/task.h"


static const char *TAG = "OFFLINE_CACHE";

static void offline_cache_task(void *pvParameters){
    ESP_ERROR_CHECK(offline_cache_init());
    if (offline_cache_download() != ESP_OK){
        ESP_LOGE(TAG,"Offline cache failed");
    }
    while (1) {
        vTaskDelay(pdMS_TO_TICKS(100000));
    }
}


void task_offline_cache_start(void){
    xTaskCreate(
        offline_cache_task,
        "offline_cache_task",
        2048,
        NULL,
        5,
        NULL
    );
}