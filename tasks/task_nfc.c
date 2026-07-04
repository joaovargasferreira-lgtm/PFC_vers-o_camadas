/*
 * task_nfc.c
 *
 * Tarefa principal de leitura de cartões NFC e controlo de acesso.
 * Fluxo por ciclo:
 *   1. Aguarda cartão NFC
 *   2. Lê o texto NDEF (data de expiração)
 *   3. Apresenta selectorr de gaveta (timeout de 10 s)
 *   4. Verifica acesso via API (ou cache offline se sem rede)
 *   5. Abre a fechadura ou regista tentativa inválida
 */

#include "task_nfc.h"
#include "freertos/FreeRTOS.h"
#include "freertos/task.h"
#include <time.h>
#include "esp_log.h"
#include "nfc.h"
#include "api.h"
#include "alarm.h"
#include "lock.h"
#include "door_sensor.h"
#include "system_state.h"
#include "offline_cache.h"
#include "wifi.h"
#include "offline_log.h"
#include "event_queue.h"
#include "display.h"

#define TAG              "TASK_NFC"
/* Timeout para leitura de cartão NFC (ms) */
#define NFC_TIMEOUT_MS    500
/* Janela de debounce para o mesmo cartão (ms) */
#define NFC_DEBOUNCE_MS   2000
/* Timeout para o utilizador seleccionar uma gaveta (ms) */
#define DRAWER_TIMEOUT_MS 10000

/* --------------------------------------------------------------------------
 * Estado do módulo
 * -------------------------------------------------------------------------- */

/* Número de gavetas configurado; definido via task_nfc_set_doors() */
static int s_num_doors = 1;

/* Último UID lido e respectivo timestamp (debounce) */
static char       s_last_uid[32] = {0};
static TickType_t s_last_read    = 0;

/* --------------------------------------------------------------------------
 * uid_is_repeated
 *
 * Retorna true se o mesmo UID foi lido há menos de NFC_DEBOUNCE_MS.
 * Actualiza o UID e o timestamp se for uma nova leitura.
 * -------------------------------------------------------------------------- */
static bool uid_is_repeated(const char *uid)
{
    TickType_t now = xTaskGetTickCount();
    if (strcmp(uid, s_last_uid) == 0 && pdTICKS_TO_MS(now - s_last_read) < NFC_DEBOUNCE_MS) {
        return true;
    }
    strcpy(s_last_uid, uid);
    s_last_read = now;
    return false;
}

/* --------------------------------------------------------------------------
 * validate_card_expiry
 *
 * Verifica se a data de expiração do cartão (formato YYYY-MM-DD) não passou.
 * Retorna true se o cartão é válido (ou se a data não puder ser interpretada).
 * -------------------------------------------------------------------------- */
static bool validate_card_expiry(const char *date_str)
{
    if (strlen(date_str) != 10) return true;
    struct tm expiry = {0};
    char *ret = strptime(date_str, "%Y-%m-%d", &expiry);
    if (ret == NULL) return true;
    time_t expiry_time = mktime(&expiry);
    time_t now;
    time(&now);
    if (now > expiry_time) {
        ESP_LOGW(TAG, "CARD EXPIRED");
        return false;
    }
    return true;
}

/* --------------------------------------------------------------------------
 * restore_ready_status
 *
 * Repõe a mensagem de standby no ecrã (com ou sem Wi-Fi).
 * -------------------------------------------------------------------------- */
static void restore_ready_status(void)
{
    display_set_status(system_state_is_wifi_ready() ? "Ready" : "Ready (offline)");
}

/* --------------------------------------------------------------------------
 * task_nfc
 *
 * Ciclo principal da tarefa de leitura NFC e controlo de acesso.
 * -------------------------------------------------------------------------- */
static void task_nfc(void *arg)
{
    nfc_card_t card;
    char       uid[32];

    while (1) {
        /* Aguarda a inicialização completa do sistema */
        if (!system_state_is_ready()) {
            vTaskDelay(pdMS_TO_TICKS(1000));
            continue;
        }

        /* Pausa enquanto o alarme estiver activo */
        if (alarm_is_active()) {
            display_set_status("! Alarm active !");
            vTaskDelay(pdMS_TO_TICKS(200));
            continue;
        }

        /* Pausa enquanto alguma gaveta estiver aberta */
        if (door_any_open()) {
            display_set_status("Door open...");
            vTaskDelay(pdMS_TO_TICKS(200));
            continue;
        }

        /* ----------------------------------------------------------------
         * 1. Aguarda cartão NFC
         * -------------------------------------------------------------- */
        if (!nfc_read_card(&card, NFC_TIMEOUT_MS)) {
            restore_ready_status();
            vTaskDelay(pdMS_TO_TICKS(20));
            display_process();
            continue;
        }

        nfc_uid_to_string(&card, uid);
        if (uid_is_repeated(uid)) continue;

        ESP_LOGI(TAG, "UID: %s", uid);
        display_set_status("Card detected...");

        /* ----------------------------------------------------------------
         * 2. Lê o texto NDEF (data de expiração)
         * -------------------------------------------------------------- */
        char card_text[64] = {0};
        bool has_text = nfc_read_text(card_text, sizeof(card_text));

        if (has_text) {
            ESP_LOGI(TAG, "CARD TEXT: %s", card_text);
            if (!validate_card_expiry(card_text)) {
                display_set_status("Card expired!");
                char datetime[32];
                wifi_get_current_datetime(datetime, sizeof(datetime));
                if (event_queue_send(EVENT_EXPIRED_CARD, uid, datetime, 0, system_state_get_device_id()) != ESP_OK) {
                    offline_log_add("e", uid, 0);
                }
                vTaskDelay(pdMS_TO_TICKS(2000));
                restore_ready_status();
                continue;
            }
        } else {
            /* Cartão sem texto NDEF válido — desconhecido/inválido */
            display_set_status("Unknown card!");
            char datetime[32];
            wifi_get_current_datetime(datetime, sizeof(datetime));
            if (event_queue_send(EVENT_UNKNOWN_CARD, uid, datetime, 0, system_state_get_device_id()) != ESP_OK) {
                offline_log_add("f", uid, 0);
            }
            alarm_register_invalid();
            vTaskDelay(pdMS_TO_TICKS(2000));
            restore_ready_status();
            continue;
        }
        
        /* Efetua reset ao contador de cartões inválidos */
        alarm_reset_counter();

        /* ----------------------------------------------------------------
         * 3. Aguarda selecção de gaveta (timeout de DRAWER_TIMEOUT_MS)
         * -------------------------------------------------------------- */
        display_set_status("Choose...");
        int  drawer_id       = 0;
        bool drawer_selected = display_select_drawer(s_num_doors, &drawer_id, DRAWER_TIMEOUT_MS);
        if (!drawer_selected) {
            ESP_LOGI(TAG, "No drawer selected (timeout) — aborting");
            restore_ready_status();
            continue;
        }
        ESP_LOGI(TAG, "Drawer selected: %d", drawer_id);

        /* ----------------------------------------------------------------
         * 4. Verifica acesso via API ou cache offline
         * -------------------------------------------------------------- */
        display_set_status("Checking access...");

        api_response_t response;
        bool     access_granted = false;
        uint32_t unlock_time    = 1000;

        esp_err_t api_result = api_check_access(&response, uid, drawer_id, system_state_get_device_id());

        if (api_result == ESP_OK) {
            if (response.access) {
                access_granted = true;
                unlock_time    = response.unlock_time;
                drawer_id      = response.drawer_id ? response.drawer_id : drawer_id;
                ESP_LOGI(TAG, "ONLINE ACCESS GRANTED (drawer=%d)", drawer_id);
            } else {
                ESP_LOGW(TAG, "ONLINE ACCESS DENIED (drawer=%d)", drawer_id);
            }
        } else {
            /* API inacessível — modo offline */
            ESP_LOGW(TAG, "API FAILED -> OFFLINE MODE");
            if (offline_cache_check_access(uid, drawer_id, &unlock_time)) {
                access_granted = true;
                offline_log_add("y", uid, drawer_id);
                ESP_LOGI(TAG, "OFFLINE ACCESS GRANTED (drawer=%d)", drawer_id);
            } else {
                offline_log_add("n", uid, drawer_id);
                ESP_LOGI(TAG, "OFFLINE ACCESS DENIED (drawer=%d)", drawer_id);
            }
        }

        /* ----------------------------------------------------------------
         * 5. Executa a decisão de acesso
         * -------------------------------------------------------------- */
        if (access_granted) {
            char status_msg[32];
            snprintf(status_msg, sizeof(status_msg), "Drawer %d open", drawer_id);
            display_set_status(status_msg);
            alarm_reset_counter();
            lock_open(drawer_id, unlock_time);
            ESP_LOGI(TAG, "ACCESS GRANTED — drawer %d unlocked for %lu ms", drawer_id, (unsigned long)unlock_time);
        } else {
            display_set_status("Access denied!");
            alarm_register_invalid();
            ESP_LOGW(TAG, "ACCESS DENIED — drawer %d", drawer_id);
            vTaskDelay(pdMS_TO_TICKS(2000));
            restore_ready_status();
        }
    }
}

/* --------------------------------------------------------------------------
 * task_nfc_set_doors
 *
 * Define o número de gavetas disponíveis para selecção (1-5).
 * Deve ser chamado antes de task_nfc_start.
 * -------------------------------------------------------------------------- */
void task_nfc_set_doors(int num_doors)
{
    if (num_doors < 1) num_doors = 1;
    if (num_doors > 5) num_doors = 5;
    s_num_doors = num_doors;
}

/* --------------------------------------------------------------------------
 * task_nfc_start
 *
 * Cria a tarefa NFC com prioridade elevada.
 * -------------------------------------------------------------------------- */
esp_err_t task_nfc_start(void)
{
    BaseType_t ret = xTaskCreate(task_nfc, "task_nfc", 4096, NULL, 5, NULL);
    return (ret == pdPASS) ? ESP_OK : ESP_FAIL;
}
