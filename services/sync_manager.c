/*
 * sync_manager.c
 *
 * Sincronização do log de eventos offline com o servidor.
 * Lê o ficheiro /sdcard/offline.txt linha a linha, coloca cada evento
 * na fila de envio e reescreve apenas os eventos que falharam para
 * novo envio na próxima sincronização.
 *
 * Formato de cada linha do ficheiro offline:
 *   device_id;drawer_id;tipo;uid;timestamp
 */

#include "sync_manager.h"
#include "freertos/FreeRTOS.h"
#include "freertos/task.h"
#include "freertos/semphr.h"
#include "esp_log.h"
#include "system_state.h"
#include "event_queue.h"
#include <stdio.h>
#include <string.h>
#include <stdlib.h>

#define TAG          "SYNC_MANAGER"
#define OFFLINE_FILE "/sdcard/offline.txt"
#define TEMP_FILE    "/sdcard/offline.tmp"

/* Mutex para garantir que apenas uma sincronização ocorre de cada vez */
static SemaphoreHandle_t s_sync_mutex = NULL;

/* --------------------------------------------------------------------------
 * sync_manager_upload_pending
 *
 * Lê o ficheiro offline.txt e coloca cada evento válido na fila de envio.
 * Os eventos que falhem a enfileirar são preservados num ficheiro temporário
 * que substitui o original no fim da operação.
 * Retorna ESP_OK mesmo que alguns eventos tenham falhado (serão reprocessados).
 * -------------------------------------------------------------------------- */
esp_err_t sync_manager_upload_pending(void)
{
    if (!system_state_is_sd_ready()) {
        ESP_LOGI(TAG, "SD card not ready, nothing to sync");
        return ESP_OK;
    }

    if (!s_sync_mutex) {
        s_sync_mutex = xSemaphoreCreateMutex();
        if (!s_sync_mutex) return ESP_ERR_NO_MEM;
    }

    if (xSemaphoreTake(s_sync_mutex, pdMS_TO_TICKS(5000)) != pdTRUE) {
        ESP_LOGW(TAG, "Could not lock sync mutex");
        return ESP_FAIL;
    }

    FILE *in = fopen(OFFLINE_FILE, "r");
    if (!in) {
        ESP_LOGI(TAG, "No offline file to sync");
        xSemaphoreGive(s_sync_mutex);
        return ESP_OK;
    }

    FILE *out = fopen(TEMP_FILE, "w");
    if (!out) {
        fclose(in);
        xSemaphoreGive(s_sync_mutex);
        return ESP_FAIL;
    }

    char line[256];
    int  sent = 0, failed = 0;

    while (fgets(line, sizeof(line), in)) {
        vTaskDelay(pdMS_TO_TICKS(200));

        /* Ponteiro móvel para strsep não perder a referência original */
        char *running = line;

        /* Tokenização por strsep — suporta campos vazios (ex: uid ausente) */
        char *device_id = strsep(&running, ";");
        char *did_str   = strsep(&running, ";");
        char *tipo      = strsep(&running, ";");
        char *uid       = strsep(&running, ";");
        char *timestamp = strsep(&running, ";");

        /* Valida os campos obrigatórios */
        if (!device_id || device_id[0] == '\0' || !tipo || tipo[0] == '\0' || !timestamp || timestamp[0] == '\0') {
            continue;
        }

        /* Remove quebras de linha no fim do timestamp */
        timestamp[strcspn(timestamp, "\r\n")] = '\0';

        /* UID vazio (;;) é tratado como NULL */
        if (uid && uid[0] == '\0') uid = NULL;

        /* Conversão segura dos campos numéricos */
        int drawer_id = (did_str && did_str[0] != '\0') ? atoi(did_str) : 0;
        int device    = (device_id && device_id[0] != '\0') ? atoi(device_id) : 0;

        esp_err_t err = event_queue_send_str(tipo, uid ? uid : "", timestamp, drawer_id, device);
        if (err != ESP_OK) {
            /* Fila cheia — preserva a linha original para o próximo sync */
            fprintf(out, "%d;%d;%s;%s;%s;\n", device, drawer_id, tipo, uid ? uid : "", timestamp);
            failed++;
            ESP_LOGW(TAG, "Failed to queue event type %s, will retry later", tipo);
        } else {
            sent++;
        }

        vTaskDelay(pdMS_TO_TICKS(50));
    }

    fclose(in);
    fclose(out);

    /* Substitui o ficheiro antigo pelo novo (apenas com os que falharam) */
    remove(OFFLINE_FILE);
    rename(TEMP_FILE, OFFLINE_FILE);

    xSemaphoreGive(s_sync_mutex);
    ESP_LOGI(TAG, "Sync finished: %d sent to queue, %d failed (kept in file)", sent, failed);
    return ESP_OK;
}

/* --------------------------------------------------------------------------
 * sync_manager_upload_pending_old
 *
 * Versão anterior do sync — usa strtok em vez de strsep.
 * Mantida por compatibilidade. Não suporta campos UID vazios correctamente.
 * -------------------------------------------------------------------------- */
esp_err_t sync_manager_upload_pending_old(void)
{
    if (!system_state_is_sd_ready()) {
        ESP_LOGI(TAG, "SD card not ready, nothing to sync");
        return ESP_OK;
    }

    if (!s_sync_mutex) {
        s_sync_mutex = xSemaphoreCreateMutex();
        if (!s_sync_mutex) return ESP_ERR_NO_MEM;
    }

    if (xSemaphoreTake(s_sync_mutex, pdMS_TO_TICKS(5000)) != pdTRUE) {
        ESP_LOGW(TAG, "Could not lock sync mutex");
        return ESP_FAIL;
    }

    FILE *in = fopen(OFFLINE_FILE, "r");
    if (!in) {
        ESP_LOGI(TAG, "No offline file to sync");
        xSemaphoreGive(s_sync_mutex);
        return ESP_OK;
    }

    FILE *out = fopen(TEMP_FILE, "w");
    if (!out) {
        fclose(in);
        xSemaphoreGive(s_sync_mutex);
        return ESP_FAIL;
    }

    char line[256];
    int  sent = 0, failed = 0;

    while (fgets(line, sizeof(line), in)) {
        vTaskDelay(pdMS_TO_TICKS(200));

        /* Tokenização com strtok (não suporta campos vazios) */
        char *device_id = strtok(line, ";");
        char *did_str   = strtok(NULL, ";");
        char *tipo      = strtok(NULL, ";");
        char *uid       = strtok(NULL, ";");
        char *timestamp = strtok(NULL, ";\n");

        if (!device_id || !tipo || !timestamp) continue;

        int drawer_id = (did_str && did_str[0] != '\0') ? atoi(did_str) : 0;
        int device    = (device_id && device_id[0] != '\0') ? atoi(device_id) : 0;

        esp_err_t err = event_queue_send_str(tipo, uid ? uid : "", timestamp, drawer_id, device);
        if (err != ESP_OK) {
            fprintf(out, "%s;%d;%s;%s;%s;\n", device_id, drawer_id, tipo, uid ? uid : "", timestamp);
            failed++;
            ESP_LOGW(TAG, "Failed to queue event type %s, will retry later", tipo);
        } else {
            sent++;
        }

        vTaskDelay(pdMS_TO_TICKS(50));
    }

    fclose(in);
    fclose(out);

    remove(OFFLINE_FILE);
    rename(TEMP_FILE, OFFLINE_FILE);

    xSemaphoreGive(s_sync_mutex);
    ESP_LOGI(TAG, "Sync finished: %d sent to queue, %d failed (kept in file)", sent, failed);
    return ESP_OK;
}
