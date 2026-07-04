/*
 * offline_log.c
 *
 * Log de eventos em ficheiro para funcionamento offline.
 * Quando a API REST está inacessível, os eventos são guardados em
 * /sdcard/offline.txt para sincronização posterior pelo sync_manager.
 *
 * Formato de cada linha:
 *   device_id;drawer_id;tipo;uid;timestamp
 */

#include "offline_log.h"
#include "wifi.h"
#include "esp_log.h"
#include "system_state.h"
#include "freertos/FreeRTOS.h"
#include "freertos/semphr.h"
#include <stdio.h>
#include <string.h>

#define TAG          "OFFLINE_LOG"
#define OFFLINE_FILE "/sdcard/offline.txt"

/* Mutex para acesso exclusivo ao ficheiro entre tarefas concorrentes */
static SemaphoreHandle_t s_file_mutex = NULL;

/* --------------------------------------------------------------------------
 * offline_log_init
 *
 * Cria o mutex de acesso ao ficheiro. Deve ser chamado no arranque.
 * -------------------------------------------------------------------------- */
esp_err_t offline_log_init(void)
{
    s_file_mutex = xSemaphoreCreateMutex();
    if (!s_file_mutex) return ESP_ERR_NO_MEM;
    return ESP_OK;
}

/* --------------------------------------------------------------------------
 * offline_log_add
 *
 * Acrescenta um evento ao ficheiro offline.txt no cartão SD.
 * Obtém o timestamp actual via Wi-Fi (ou placeholder se sem hora).
 * Retorna ESP_FAIL se o SD não estiver pronto ou o ficheiro não puder ser aberto.
 * -------------------------------------------------------------------------- */
esp_err_t offline_log_add(const char *tipo, const char *uid, int drawer)
{
    if (!system_state_is_sd_ready()) {
        ESP_LOGW(TAG, "SD card not ready, event lost");
        return ESP_FAIL;
    }

    if (!s_file_mutex) return ESP_ERR_INVALID_STATE;

    if (xSemaphoreTake(s_file_mutex, pdMS_TO_TICKS(1000)) != pdTRUE) {
        ESP_LOGE(TAG, "Could not lock file mutex");
        return ESP_FAIL;
    }

    FILE *f = fopen(OFFLINE_FILE, "a");
    if (!f) {
        ESP_LOGE(TAG, "Failed opening offline.txt");
        xSemaphoreGive(s_file_mutex);
        return ESP_FAIL;
    }

    char datetime[32];
    wifi_get_current_datetime(datetime, sizeof(datetime));

    fprintf(f, "%d;%d;%s;%s;%s\n", system_state_get_device_id(), drawer, tipo, uid ? uid : "", datetime);
    fclose(f);

    xSemaphoreGive(s_file_mutex);
    ESP_LOGI(TAG, "Offline event saved");
    return ESP_OK;
}
