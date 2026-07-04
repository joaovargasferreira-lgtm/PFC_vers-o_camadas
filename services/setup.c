/*
 * setup.c
 *
 * Assistente de configuração inicial do sistema.
 * Executa três fases em sequência:
 *   1. Ligação Wi-Fi (scan de redes → selecção → password, ou leitura do SD)
 *   2. Definição do ID do armário (teclado numérico ou leitura do SD)
 *   3. Selecção do número de gavetas (botões ou leitura do SD)
 * Os valores são persistidos no cartão SD para reutilização nos arranques seguintes.
 */

#include "setup.h"
#include <string.h>
#include "esp_log.h"
#include "esp_wifi.h"
#include "display.h"
#include "storage.h"
#include "wifi.h"

static const char *TAG = "SETUP";

/* Timeouts para cada ecrã de configuração (ms) */
#define WIFI_TIMEOUT_MS       10000
#define DOOR_TIMEOUT_MS       10000
#define DEVICE_ID_TIMEOUT_MS  10000
/* Número máximo de redes Wi-Fi listadas no scan */
#define MAX_APS               20

/* --------------------------------------------------------------------------
 * Tipos internos
 * -------------------------------------------------------------------------- */

/* Resultado da tentativa de ligação Wi-Fi por scan */
typedef enum {
    SCAN_RESULT_CONNECTED,    /* credenciais aceites, Wi-Fi activo */
    SCAN_RESULT_SKIPPED,      /* utilizador não seleccionou rede ou timeout */
    SCAN_RESULT_BAD_CREDS,    /* SSID seleccionado mas password incorrecta */
} scan_result_t;

/* --------------------------------------------------------------------------
 * try_wifi_from_scan
 *
 * Faz scan de redes, apresenta a lista no ecrã, pede a password ao utilizador
 * e tenta ligar. Persiste as credenciais no SD se a ligação for bem sucedida.
 * -------------------------------------------------------------------------- */
static scan_result_t try_wifi_from_scan(setup_result_t *cfg, wifi_ap_record_t *aps)
{
    uint16_t ap_count = MAX_APS;

    ESP_LOGI(TAG, "Scanning WiFi");
    esp_err_t err = wifi_scan_networks(aps, &ap_count, pdMS_TO_TICKS(10000));
    if (err != ESP_OK || ap_count == 0) {
        ESP_LOGW(TAG, "No APs found (err=%s)", esp_err_to_name(err));
        return SCAN_RESULT_SKIPPED;
    }

    /* Apresenta a lista de redes no ecrã e aguarda selecção */
    char selected_ssid[33] = {0};
    bool wifi_selected = display_select_wifi(aps, ap_count, selected_ssid, sizeof(selected_ssid), WIFI_TIMEOUT_MS);
    if (!wifi_selected) {
        ESP_LOGI(TAG, "No WiFi selected by user");
        return SCAN_RESULT_SKIPPED;
    }
    ESP_LOGI(TAG, "SSID selected: %s", selected_ssid);

    /* Pede a password via teclado no ecrã */
    char password[65] = {0};
    bool password_ok = display_enter_password(password, sizeof(password));
    if (!password_ok) {
        ESP_LOGW(TAG, "Password entry cancelled");
        return SCAN_RESULT_SKIPPED;
    }

    ESP_ERROR_CHECK(wifi_set_credentials(selected_ssid, password));
    err = wifi_init_sta();
    if (err != ESP_OK) {
        ESP_LOGW(TAG, "Wrong credentials for SSID '%s', retrying scan", selected_ssid);
        wifi_pause_reconnect();
        wifi_reset();
        return SCAN_RESULT_BAD_CREDS;
    }

    /* Ligação bem sucedida — persiste as credenciais e preenche cfg */
    storage_save_wifi(selected_ssid, password);
    strncpy(cfg->ssid,     selected_ssid, sizeof(cfg->ssid)     - 1);
    strncpy(cfg->password, password,      sizeof(cfg->password) - 1);
    wifi_resume_reconnect();

    return SCAN_RESULT_CONNECTED;
}

/* --------------------------------------------------------------------------
 * try_wifi_from_storage
 *
 * Tenta carregar as credenciais Wi-Fi guardadas no SD e ligar.
 * Retorna true se as credenciais foram carregadas (mesmo que a ligação falhe).
 * -------------------------------------------------------------------------- */
static bool try_wifi_from_storage(setup_result_t *cfg)
{
    ESP_LOGI(TAG, "Loading wifi.cfg");
    if (!storage_load_wifi(cfg->ssid, sizeof(cfg->ssid), cfg->password, sizeof(cfg->password))) {
        ESP_LOGE(TAG, "No WiFi configuration on SD card");
        return false;
    }

    /* Remove possíveis caracteres de newline nas strings lidas do ficheiro */
    cfg->ssid[strcspn(cfg->ssid, "\r\n")]         = '\0';
    cfg->password[strcspn(cfg->password, "\r\n")] = '\0';

    ESP_LOGI(TAG, "Using saved WiFi SSID='%s'", cfg->ssid);
    ESP_ERROR_CHECK(wifi_set_credentials(cfg->ssid, cfg->password));

    esp_err_t err = wifi_init_sta();
    if (err != ESP_OK) {
        ESP_LOGW(TAG, "WiFi connect failed with saved credentials");
    }

    return true;
}

/* --------------------------------------------------------------------------
 * resolve_device_id
 *
 * Apresenta o teclado numérico para introdução do ID do armário (1-99).
 * Se o timeout expirar, tenta carregar o valor guardado no SD.
 * Como último recurso, usa o valor por defeito definido em Kconfig.
 * -------------------------------------------------------------------------- */
static void resolve_device_id(setup_result_t *cfg)
{
    int  id         = 0;
    bool id_entered = display_enter_device_id(&id, DEVICE_ID_TIMEOUT_MS);

    if (id_entered) {
        /* Valida o intervalo — o ecrã só deve emitir 1-99, mas por segurança */
        if (id < 1 || id > 99) {
            ESP_LOGW(TAG, "Device ID %d out of range, defaulting to 1", id);
            id = 1;
        }
        storage_save_device_id(id);
        cfg->device_id = id;
    } else {
        if (!storage_load_device_id(&cfg->device_id)) {
            /* Último recurso: valor por defeito do Kconfig */
            cfg->device_id = CONFIG_DEVICE_ID;
            if (cfg->device_id < 1 || cfg->device_id > 99) cfg->device_id = 1;
            ESP_LOGW(TAG, "No device ID config found, using default (%d)", cfg->device_id);
        }
    }

    ESP_LOGI(TAG, "Device ID=%d", cfg->device_id);
}

/* --------------------------------------------------------------------------
 * resolve_doors
 *
 * Apresenta botões de selecção do número de gavetas (1-5).
 * Se o timeout expirar, tenta carregar o valor guardado no SD.
 * -------------------------------------------------------------------------- */
static void resolve_doors(setup_result_t *cfg)
{
    int  doors          = 0;
    bool doors_selected = display_select_doors(&doors, DOOR_TIMEOUT_MS);

    if (doors_selected) {
        if (doors < 1 || doors > 5) {
            ESP_LOGW(TAG, "Door count %d out of range, defaulting to 1", doors);
            doors = 1;
        }
        storage_save_doors(doors);
        cfg->doors = doors;
    } else {
        if (!storage_load_doors(&cfg->doors)) {
            ESP_LOGW(TAG, "No door config found, defaulting to 1");
            cfg->doors = 1;
        }
    }

    ESP_LOGI(TAG, "Doors=%d", cfg->doors);
}

/* --------------------------------------------------------------------------
 * setup_run
 *
 * Executa as três fases de configuração em sequência.
 * Bloqueia até todas as fases estarem completas.
 * Preenche cfg com os valores configurados e retorna ESP_OK.
 * -------------------------------------------------------------------------- */
esp_err_t setup_run(setup_result_t *cfg)
{
    if (cfg == NULL) return ESP_ERR_INVALID_ARG;

    wifi_ap_record_t *aps = calloc(MAX_APS, sizeof(wifi_ap_record_t));
    if (aps == NULL) {
        ESP_LOGE(TAG, "Failed to allocate AP list");
        return ESP_ERR_NO_MEM;
    }

    /* Fase 1 — Wi-Fi */
    while (true) {
        memset(cfg, 0, sizeof(setup_result_t));
        scan_result_t result = try_wifi_from_scan(cfg, aps);

        if (result == SCAN_RESULT_CONNECTED) break;
        if (result == SCAN_RESULT_BAD_CREDS) continue;

        /* SCAN_RESULT_SKIPPED: tenta credenciais guardadas no SD */
        if (try_wifi_from_storage(cfg)) {
            if (wifi_is_connected()) break;
            ESP_LOGW(TAG, "Saved credentials failed, restarting setup");
            wifi_pause_reconnect();
            wifi_reset();
        } else {
            ESP_LOGE(TAG, "No WiFi configuration available, retrying");
            vTaskDelay(pdMS_TO_TICKS(1000));
        }
    }
    ESP_LOGI(TAG, "WiFi ready, SSID='%s'", cfg->ssid);

    /* Fase 2 — ID do armário */
    resolve_device_id(cfg);

    /* Fase 3 — Número de gavetas */
    resolve_doors(cfg);

    free(aps);
    return ESP_OK;
}
