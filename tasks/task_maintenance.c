/*
 * task_maintenance.c
 *
 * Tarefa de manutenção periódica do sistema.
 * Executada a cada 24 horas (ou a cada 5 minutos se sem Wi-Fi):
 *   - Ressincroniza a hora via NTP
 *   - Actualiza a cache de acessos offline a partir do servidor
 */

#include "task_maintenance.h"
#include "freertos/FreeRTOS.h"
#include "freertos/task.h"
#include "offline_cache.h"
#include "wifi.h"
#include "esp_log.h"

static const char *TAG = "TASK_MAINTENANCE";

/* Intervalos de espera em ticks FreeRTOS */
#define TICKS_24H  (24UL * 60UL * 60UL * configTICK_RATE_HZ)
#define TICKS_5MIN ( 5UL * 60UL        * configTICK_RATE_HZ)

/* --------------------------------------------------------------------------
 * maintenance_task
 *
 * Aguarda 24 horas após o arranque e depois executa as tarefas de manutenção
 * periodicamente. Se não houver Wi-Fi, retentar a cada 5 minutos.
 * -------------------------------------------------------------------------- */
static void maintenance_task(void *arg)
{
    /* Aguarda o arranque completo do sistema antes da primeira execução */
    vTaskDelay(TICKS_24H);

    while (1) {
        if (wifi_is_connected()) {
            wifi_sync_time();
            offline_cache_download();
            vTaskDelay(TICKS_24H);
        } else {
            ESP_LOGW(TAG, "WiFi not connected, retrying in 5 min");
            vTaskDelay(TICKS_5MIN);
        }
    }
}

/* --------------------------------------------------------------------------
 * task_maintenance_start
 *
 * Cria a tarefa de manutenção periódica com prioridade baixa.
 * -------------------------------------------------------------------------- */
esp_err_t task_maintenance_start(void)
{
    BaseType_t ret = xTaskCreate(maintenance_task, "maintenance_task", 4096, NULL, 2, NULL);
    return (ret == pdPASS) ? ESP_OK : ESP_FAIL;
}
