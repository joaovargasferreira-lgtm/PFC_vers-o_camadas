#include "task_ntp.h"
#include "esp_sntp.h"
#include "esp_log.h"
#include "wifi.h"
#include "rtc.h"
#include "system_state.h"
#include <time.h>
#include "freertos/FreeRTOS.h"
#include "freertos/task.h"

static const char *TAG = "NTP";

static void ntp_sync_time(void)
{
    ESP_LOGI(TAG, "Syncing time with NTP...");

    esp_sntp_setoperatingmode(SNTP_OPMODE_POLL);
    esp_sntp_setservername(0, "pool.ntp.org");
    esp_sntp_init();

    // Espera até ter tempo válido
    time_t now = 0;
    struct tm timeinfo = {0};

    int retry = 0;
    const int retry_count = 10;

    setenv("TZ", "WET0WEST,M3.5.0/1,M10.5.0", 1);
    tzset();

    while (timeinfo.tm_year < (2020 - 1900) && ++retry < retry_count)
    {
        ESP_LOGI(TAG, "Waiting for system time... (%d)", retry);
        vTaskDelay(pdMS_TO_TICKS(2000));
        time(&now);
        localtime_r(&now, &timeinfo);
    }

    if (retry < retry_count)
    {
        rtc_set_time(now);
        ESP_LOGI(TAG, "Time updated!");
    }
    else
    {
        ESP_LOGW(TAG, "Failed to sync time");
    }

    esp_sntp_stop();
}

static void ntp_task(void *arg)
{
    // Espera WiFi
    while (!wifi_is_connected())
    {
        ESP_LOGI(TAG, "Waiting for WiFi...");
        vTaskDelay(pdMS_TO_TICKS(10000));
    }

    while (1)
    {
        ntp_sync_time();
        system_state_set_time_ready(true);
        while(1)
        {
            print_current_time();
            vTaskDelay(pdMS_TO_TICKS(30000));
        }
        // Atualiza a cada 1 hora
        vTaskDelay(pdMS_TO_TICKS(3600000));
    }
}

void task_ntp_start(void)
{
    xTaskCreate(
        ntp_task,
        "ntp_task",
        4096,
        NULL,
        5,
        NULL
    );
}