idf_component_register(
    SRCS "alarm.c" "lock.c" "nfc.c" "led.c" "rtc.c" "wifi.c" "sdcard.c" "display.c" "door_sensor.c"
    INCLUDE_DIRS "include"
    REQUIRES driver log esp_wifi esp_event nvs_flash garag__esp-idf-pn532 esp_http_client cjson fatfs
)