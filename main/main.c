#include "esp_log.h"
#include "task_nfc.h"
#include "task_wifi.h"
#include "task_ntp.h"
#include "task_led.h"
#include "task_maintenance.h"
#include "task_offline_cache.h"
#include "system_state.h"
#include "task_sdcard.h"
#include "task_door_sensor.h"

#define TAG "MAIN"

void app_main(void) {
    system_state_init();
    ESP_LOGI(TAG, "Starting LED");
    task_led_start();
    ESP_LOGI(TAG, "Starting NFC P.39");
    task_nfc_start();
    ESP_LOGI(TAG, "Starting Wifi");
    task_wifi_start();
    ESP_LOGI(TAG, "Starting NTP");
    task_ntp_start();
    ESP_LOGI(TAG, "Starting sdcard");
    task_sdcard_start();
    ESP_LOGI(TAG, "Starting Maintenance");
    task_maintenance_start();
    ESP_LOGI(TAG, "Starting Door Sensor");
    task_door_sensor_start(3);
    ESP_LOGI(TAG, "Starting Offline Cache");
    task_offline_cache_start();

}