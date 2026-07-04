/*
 * wifi.c
 *
 * Gestão da ligação Wi-Fi em modo Station (STA).
 * Inclui reconexão automática, sincronização de hora via NTP (SNTP),
 * scan de redes disponíveis e sincronização do log offline ao reconectar.
 */

#include "wifi.h"
#include "freertos/FreeRTOS.h"
#include "freertos/task.h"
#include "freertos/event_groups.h"
#include "esp_wifi.h"
#include "esp_event.h"
#include "esp_log.h"
#include "esp_netif.h"
#include "esp_sntp.h"
#include "sdkconfig.h"
#include <string.h>
#include <sys/time.h>

/* Bit do event group que indica ligação Wi-Fi estabelecida */
#define WIFI_CONNECTED_BIT BIT0

static const char *TAG = "WIFI";

/* Grupo de eventos para sinalizar o estado da ligação */
static EventGroupHandle_t s_wifi_event_group;

/* Handle da tarefa de reconexão automática */
static TaskHandle_t s_reconnect_task_handle = NULL;

/* Flags de controlo do estado interno */
static bool s_auto_connect_enabled   = true;
static bool s_wifi_connected         = false;
static bool s_wifi_initialized       = false;
static bool s_reconnect_task_running = false;
static bool s_handlers_registered    = false;

/* Interface de rede e handles de registo de eventos */
static esp_netif_t                  *s_wifi_netif = NULL;
static esp_event_handler_instance_t  s_any_id;
static esp_event_handler_instance_t  s_got_ip;

/* Credenciais Wi-Fi em memória */
static char s_wifi_ssid[33]     = {0};
static char s_wifi_password[65] = {0};

/* Declaração antecipada do sync_manager (evita incluir o header) */
extern void sync_manager_upload_pending(void);

/* --------------------------------------------------------------------------
 * wifi_set_credentials
 *
 * Actualiza as credenciais Wi-Fi em memória (SSID e password).
 * -------------------------------------------------------------------------- */
esp_err_t wifi_set_credentials(const char *ssid, const char *password)
{
    if (ssid == NULL || password == NULL) return ESP_ERR_INVALID_ARG;
    strncpy(s_wifi_ssid,     ssid,     sizeof(s_wifi_ssid)     - 1);
    strncpy(s_wifi_password, password, sizeof(s_wifi_password) - 1);
    ESP_LOGI(TAG, "WiFi credentials updated");
    return ESP_OK;
}

/* --------------------------------------------------------------------------
 * reconnect_task
 *
 * Tarefa FreeRTOS que tenta reconectar ao Wi-Fi a cada 10 segundos
 * enquanto a ligação estiver em baixo.
 * -------------------------------------------------------------------------- */
static void reconnect_task(void *pv)
{
    while (1) {
        if (!s_wifi_connected) {
            ESP_LOGW(TAG, "Trying reconnect...");
            esp_wifi_connect();
        }
        vTaskDelay(pdMS_TO_TICKS(10000));
    }
}

/* --------------------------------------------------------------------------
 * sync_task
 *
 * Tarefa one-shot criada ao reconectar — aguarda 3 segundos e sincroniza
 * os eventos offline pendentes com o servidor.
 * -------------------------------------------------------------------------- */
static void sync_task(void *pv)
{
    vTaskDelay(pdMS_TO_TICKS(3000));
    if (wifi_is_connected()) {
        ESP_LOGI(TAG, "Starting offline sync");
        sync_manager_upload_pending();
        ESP_LOGI(TAG, "Offline sync finished");
    }
    vTaskDelete(NULL);
}

/* --------------------------------------------------------------------------
 * event_handler
 *
 * Callback de eventos Wi-Fi e IP do ESP-IDF.
 * Gere os estados de arranque, desconexão e obtenção de IP.
 * Ao obter IP pela primeira vez depois de desligar, arranca a sync_task.
 * -------------------------------------------------------------------------- */
static void event_handler(void *arg, esp_event_base_t event_base, int32_t event_id, void *event_data)
{
    if (event_base == WIFI_EVENT && event_id == WIFI_EVENT_STA_START) {
        ESP_LOGI(TAG, "WiFi started");
        if (s_auto_connect_enabled) esp_wifi_connect();
    } else if (event_base == WIFI_EVENT && event_id == WIFI_EVENT_STA_DISCONNECTED) {
        ESP_LOGW(TAG, "WiFi disconnected");
        s_wifi_connected = false;
        xEventGroupClearBits(s_wifi_event_group, WIFI_CONNECTED_BIT);
    } else if (event_base == IP_EVENT && event_id == IP_EVENT_STA_GOT_IP) {
        ip_event_got_ip_t *event = (ip_event_got_ip_t *)event_data;
        ESP_LOGI(TAG, "IP obtained: " IPSTR, IP2STR(&event->ip_info.ip));
        bool was_disconnected = !s_wifi_connected;
        s_wifi_connected = true;
        xEventGroupSetBits(s_wifi_event_group, WIFI_CONNECTED_BIT);
        /* Arranca a sincronização offline apenas quando reconecta */
        if (was_disconnected) {
            xTaskCreate(sync_task, "sync_task", 4096, NULL, 4, NULL);
        }
    }
}

/* --------------------------------------------------------------------------
 * wifi_init_sta
 *
 * Inicializa o Wi-Fi em modo Station, regista os handlers de eventos,
 * configura as credenciais e aguarda ligação (até 15 segundos).
 * Retorna ESP_OK se a ligação foi estabelecida.
 * -------------------------------------------------------------------------- */
esp_err_t wifi_init_sta(void)
{
    if (s_wifi_initialized) {
        ESP_LOGI(TAG, "WiFi already initialized");
        return ESP_OK;
    }

    s_wifi_event_group = xEventGroupCreate();
    ESP_ERROR_CHECK(esp_netif_init());

    esp_err_t err = esp_event_loop_create_default();
    if (err != ESP_OK && err != ESP_ERR_INVALID_STATE) return err;

    if (s_wifi_netif == NULL) s_wifi_netif = esp_netif_create_default_wifi_sta();

    wifi_init_config_t cfg = WIFI_INIT_CONFIG_DEFAULT();
    ESP_ERROR_CHECK(esp_wifi_init(&cfg));

    if (!s_handlers_registered) {
        ESP_LOGI(TAG, "Registering WiFi event handlers");
        ESP_ERROR_CHECK(esp_event_handler_instance_register(WIFI_EVENT, ESP_EVENT_ANY_ID, &event_handler, NULL, &s_any_id));
        ESP_ERROR_CHECK(esp_event_handler_instance_register(IP_EVENT, IP_EVENT_STA_GOT_IP, &event_handler, NULL, &s_got_ip));
        s_handlers_registered = true;
    }

    esp_wifi_disconnect();
    vTaskDelay(pdMS_TO_TICKS(500));

    /* Configura as credenciais e o modo de autenticação */
    wifi_config_t wifi_config = {0};
    strncpy((char *)wifi_config.sta.ssid,     s_wifi_ssid,     sizeof(wifi_config.sta.ssid)     - 1);
    strncpy((char *)wifi_config.sta.password,  s_wifi_password, sizeof(wifi_config.sta.password) - 1);
    wifi_config.sta.threshold.authmode = WIFI_AUTH_WPA2_PSK;

    ESP_ERROR_CHECK(esp_wifi_set_mode(WIFI_MODE_STA));
    ESP_LOGI(TAG, "SSID='%s' PASS='%s'", s_wifi_ssid, s_wifi_password);
    ESP_ERROR_CHECK(esp_wifi_set_config(WIFI_IF_STA, &wifi_config));
    ESP_ERROR_CHECK(esp_wifi_start());

    /* Arranca a tarefa de reconexão automática se não estiver activa */
    if (!s_reconnect_task_running) {
        s_reconnect_task_running = true;
        xTaskCreate(reconnect_task, "wifi_reconnect", 2048, NULL, 3, &s_reconnect_task_handle);
    }

    /* Aguarda ligação por até 15 segundos */
    ESP_LOGI(TAG, "Waiting for WiFi connection...");
    EventBits_t bits = xEventGroupWaitBits(s_wifi_event_group, WIFI_CONNECTED_BIT, pdFALSE, pdFALSE, pdMS_TO_TICKS(15000));

    if (bits & WIFI_CONNECTED_BIT) {
        ESP_LOGI(TAG, "Connected to %s", s_wifi_ssid);
        s_wifi_initialized = true;
        
        /*    WIFI_PS_NONE: Desativa a poupança de energia. O rádio fica sempre ligado, mas consome mais corrente (~100-120mA constantes).
        *     WIFI_PS_MIN_MODEM: Modo padrão (poupança mínima).
        *     WIFI_PS_MAX_MODEM: Poupança máxima (maior latência ainda). */
        esp_wifi_set_ps(WIFI_PS_NONE); 
        return ESP_OK;
    }

    ESP_LOGE(TAG, "WiFi startup failed");
    return ESP_FAIL;
}

/* --------------------------------------------------------------------------
 * wifi_sync_time
 *
 * Sincroniza a hora do sistema via NTP (pool.ntp.org).
 * Tenta até 3 vezes com um timeout de 15 segundos por tentativa.
 * Retorna true se a sincronização foi bem sucedida.
 * -------------------------------------------------------------------------- */
bool wifi_sync_time(void)
{
    if (!s_wifi_connected) {
        ESP_LOGW(TAG, "Cannot sync time without WiFi");
        return false;
    }

    /* Configura o fuso horário para Portugal (WET/WEST) */
    setenv("TZ", "WET0WEST,M3.5.0/1,M10.5.0", 1);
    tzset();

    const int max_attempts      = 3;
    const int polls_per_attempt = 30;   /* 30 x 500ms = 15s por tentativa */

    for (int attempt = 1; attempt <= max_attempts; attempt++) {
        ESP_LOGI(TAG, "Syncing time with NTP (attempt %d/%d)", attempt, max_attempts);

        if (esp_sntp_enabled()) esp_sntp_stop();
        esp_sntp_setoperatingmode(SNTP_OPMODE_POLL);
        esp_sntp_setservername(0, "pool.ntp.org");
        esp_sntp_init();

        time_t    now      = 0;
        struct tm timeinfo = {0};

        for (int poll = 0; poll < polls_per_attempt; poll++) {
            vTaskDelay(pdMS_TO_TICKS(500));
            time(&now);
            localtime_r(&now, &timeinfo);
            if (timeinfo.tm_year >= (2024 - 1900)) {
                ESP_LOGI(TAG, "Time synchronized");
                return true;
            }
        }

        ESP_LOGW(TAG, "NTP attempt %d/%d timed out", attempt, max_attempts);
        vTaskDelay(pdMS_TO_TICKS(2000));
    }

    ESP_LOGE(TAG, "NTP sync failed after %d attempts", max_attempts);
    return false;
}

/* --------------------------------------------------------------------------
 * wifi_sync_time_old
 *
 * Versão anterior da sincronização NTP — tentativa única sem retry.
 * Mantida por compatibilidade.
 * -------------------------------------------------------------------------- */
bool wifi_sync_time_old(void)
{
    if (!s_wifi_connected) {
        ESP_LOGW(TAG, "Cannot sync time without WiFi");
        return false;
    }

    ESP_LOGI(TAG, "Syncing time with NTP");
    setenv("TZ", "WET0WEST,M3.5.0/1,M10.5.0", 1);
    tzset();

    if (esp_sntp_enabled()) esp_sntp_stop();
    esp_sntp_setoperatingmode(SNTP_OPMODE_POLL);
    esp_sntp_setservername(0, "pool.ntp.org");
    esp_sntp_init();

    time_t    now      = 0;
    struct tm timeinfo = {0};
    int       retry    = 0;

    while (timeinfo.tm_year < (2024 - 1900) && retry < 30) {
        vTaskDelay(pdMS_TO_TICKS(500));
        time(&now);
        localtime_r(&now, &timeinfo);
        retry++;
    }

    if (timeinfo.tm_year >= (2024 - 1900)) {
        ESP_LOGI(TAG, "Time synchronized");
        return true;
    }

    ESP_LOGW(TAG, "NTP sync failed");
    return false;
}

/* --------------------------------------------------------------------------
 * wifi_get_current_datetime
 *
 * Preenche buffer com a data/hora actual no formato "YYYY-MM-DD HH:MM:SS".
 * Se o relógio não estiver sincronizado, usa o placeholder "2024-01-01 00:00:00".
 * -------------------------------------------------------------------------- */
void wifi_get_current_datetime(char *buffer, size_t len)
{
    struct timeval tv;
    struct tm      timeinfo;

    gettimeofday(&tv, NULL);

    /* Relógio não sincronizado (epoch muito baixo) */
    if (tv.tv_sec < 100000) {
        snprintf(buffer, len, "2024-01-01 00:00:00");
        return;
    }

    localtime_r(&tv.tv_sec, &timeinfo);
    strftime(buffer, len, "%Y-%m-%d %H:%M:%S", &timeinfo);
}

/* --------------------------------------------------------------------------
 * wifi_is_connected
 *
 * Retorna true se a ligação Wi-Fi estiver activa.
 * -------------------------------------------------------------------------- */
bool wifi_is_connected(void)
{
    return s_wifi_connected;
}

/* --------------------------------------------------------------------------
 * wifi_force_reconnect
 *
 * Força uma tentativa imediata de reconexão.
 * -------------------------------------------------------------------------- */
void wifi_force_reconnect(void)
{
    esp_wifi_connect();
}

/* --------------------------------------------------------------------------
 * wifi_scan_networks
 *
 * Faz scan das redes Wi-Fi disponíveis e preenche o array aps.
 * Desactiva a reconexão automática durante o scan para não interferir.
 * -------------------------------------------------------------------------- */
esp_err_t wifi_scan_networks(wifi_ap_record_t *aps, uint16_t *count, TickType_t timeout_ticks)
{
    ESP_LOGI(TAG, "wifi_scan_networks START");
    s_auto_connect_enabled = false;

    if (aps == NULL || count == NULL) return ESP_ERR_INVALID_ARG;

    /* Inicializa o Wi-Fi se ainda não estiver inicializado */
    if (!s_wifi_initialized) {
        ESP_ERROR_CHECK(esp_netif_init());
        esp_err_t err = esp_event_loop_create_default();
        if (err != ESP_OK && err != ESP_ERR_INVALID_STATE) return err;
        if (s_wifi_netif == NULL) s_wifi_netif = esp_netif_create_default_wifi_sta();
        wifi_init_config_t cfg = WIFI_INIT_CONFIG_DEFAULT();
        ESP_ERROR_CHECK(esp_wifi_init(&cfg));
        ESP_ERROR_CHECK(esp_wifi_set_mode(WIFI_MODE_STA));
        ESP_ERROR_CHECK(esp_wifi_start());
    }

    wifi_scan_config_t scan_config = {.show_hidden = false};
    ESP_LOGI(TAG, "Starting WiFi scan");

    esp_err_t err = esp_wifi_scan_start(&scan_config, true);
    if (err != ESP_OK) {
        ESP_LOGE(TAG, "Scan failed: %s", esp_err_to_name(err));
        return err;
    }

    ESP_LOGI(TAG, "WiFi scan finished");

    uint16_t found = *count;
    ESP_LOGI(TAG, "Reading AP records");
    ESP_ERROR_CHECK(esp_wifi_scan_get_ap_records(&found, aps));
    *count = found;
    ESP_LOGI(TAG, "Found %u APs", found);

    s_auto_connect_enabled = true;
    return ESP_OK;
}

/* --------------------------------------------------------------------------
 * wifi_reset
 *
 * Desliga o Wi-Fi e limpa o flag de ligação (usado antes de reconfigurar).
 * -------------------------------------------------------------------------- */
void wifi_reset(void)
{
    s_wifi_connected = false;
    esp_wifi_disconnect();
    vTaskDelay(pdMS_TO_TICKS(500));
    esp_wifi_stop();
    vTaskDelay(pdMS_TO_TICKS(500));
}

/* --------------------------------------------------------------------------
 * wifi_pause_reconnect
 *
 * Elimina a tarefa de reconexão automática (usado durante o setup).
 * -------------------------------------------------------------------------- */
void wifi_pause_reconnect(void)
{
    if (s_reconnect_task_handle) {
        vTaskDelete(s_reconnect_task_handle);
        s_reconnect_task_handle  = NULL;
        s_reconnect_task_running = false;
        ESP_LOGI(TAG, "Reconnect task paused");
    }
}

/* --------------------------------------------------------------------------
 * wifi_resume_reconnect
 *
 * Recria a tarefa de reconexão automática após o setup.
 * -------------------------------------------------------------------------- */
void wifi_resume_reconnect(void)
{
    if (!s_reconnect_task_running) {
        s_reconnect_task_running = true;
        xTaskCreate(reconnect_task, "wifi_reconnect", 2048, NULL, 3, &s_reconnect_task_handle);
        ESP_LOGI(TAG, "Reconnect task resumed");
    }
}
