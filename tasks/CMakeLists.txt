idf_component_register(
    SRCS "task_nfc.c" "task_wifi.c" "task_ntp.c" "task_led.c" "task_alarm.c" "task_maintenance.c" "task_offline_cache.c" "task_offline_cache.c" "task_sdcard.c" "task_door_sensor.c"
    INCLUDE_DIRS "include"
    REQUIRES freertos drivers log lwip services
)