#include "task_wifi.h"
#include "wifi.h"
#include "esp_log.h"
#include "freertos/FreeRTOS.h"
#include "freertos/task.h"
#include "system_state.h"

static const char *TAG = "TASK_WIFI";

#define WIFI_SSID "Teste"
#define WIFI_PASS "12345678"

static void wifi_task(void *arg)
{
    ESP_LOGI(TAG, "Initializing WiFi...");

    wifi_init();
    
    wifi_connect(WIFI_SSID, WIFI_PASS);
    system_state_set_wifi_ready(true);
    ESP_LOGI(TAG, "WiFi started");

while (1)
    {
        ESP_LOGI(TAG, "Checking WiFi connection...");

        wifi_check_connection();

        // Se não estiver ligado, tenta reconectar
        if (!wifi_is_connected())
        {
            ESP_LOGW(TAG, "WiFi disconnected, reconnecting...");

            wifi_connect(WIFI_SSID, WIFI_PASS);
        }

        vTaskDelay(pdMS_TO_TICKS(60000));
    }

}

void task_wifi_start(void)
{
    xTaskCreate(
        wifi_task,
        "wifi_task",
        4096,
        NULL,
        5,
        NULL
    );
}