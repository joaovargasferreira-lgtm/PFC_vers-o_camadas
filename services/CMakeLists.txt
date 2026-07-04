idf_component_register(
    SRCS "offline_log.c" "api.c" "offline_cache.c" "system_state.c" "sync_manager.c" "event_queue.c" "setup.c" "storage.c"
    INCLUDE_DIRS "include"
    REQUIRES drivers log esp_wifi esp_event nvs_flash garag__esp-idf-pn532 esp_http_client cjson
)