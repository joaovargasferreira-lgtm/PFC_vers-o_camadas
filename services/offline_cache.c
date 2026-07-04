/*
 * offline_cache.c
 *
 * Cache local de cartões com acesso autorizado para funcionamento offline.
 * A lista é descarregada do servidor via HTTP e mantida em memória RAM.
 * É consultada quando a API REST está inacessível, permitindo abrir
 * gavetas sem ligação à rede.
 */

#include "offline_cache.h"
#include "esp_log.h"
#include "esp_http_client.h"
#include "cJSON.h"
#include <string.h>
#include <stdio.h>
#include "system_state.h"

#define TAG "OFFLINE_CACHE"

#ifndef CONFIG_SERVER_API_IP_PORT
#define CONFIG_SERVER_API_IP_PORT "192.168.1.31:5000"
#endif

/* URL do endpoint que devolve a lista de acessos autorizados */
#define OFFLINE_LIST_URL "http://" CONFIG_SERVER_API_IP_PORT "/api/armario/list"

/* Cache em memória RAM */
static offline_access_t s_cards[MAX_OFFLINE_CARDS];
static int              s_card_count = 0;

/* Buffer de resposta HTTP para o JSON recebido */
static char s_resp_buf[8192];
static int  s_resp_len = 0;

/* --------------------------------------------------------------------------
 * http_event_handler
 *
 * Callback do cliente HTTP — acumula os dados recebidos no buffer de resposta.
 * -------------------------------------------------------------------------- */
static esp_err_t http_event_handler(esp_http_client_event_t *evt)
{
    if (evt->event_id == HTTP_EVENT_ON_DATA) {
        if (s_resp_len + evt->data_len >= (int)sizeof(s_resp_buf)) {
            ESP_LOGE(TAG, "Response buffer overflow");
            return ESP_FAIL;
        }
        memcpy(s_resp_buf + s_resp_len, evt->data, evt->data_len);
        s_resp_len += evt->data_len;
        s_resp_buf[s_resp_len] = '\0';
    }
    return ESP_OK;
}

/* --------------------------------------------------------------------------
 * offline_cache_init
 *
 * Inicializa a cache (limpa o array e o contador).
 * -------------------------------------------------------------------------- */
esp_err_t offline_cache_init(void)
{
    s_card_count = 0;
    memset(s_cards, 0, sizeof(s_cards));
    return ESP_OK;
}

/* --------------------------------------------------------------------------
 * offline_cache_download
 *
 * Descarrega a lista de acessos autorizados do servidor e preenche a cache.
 * Retorna ESP_OK se o download e parsing foram bem sucedidos.
 * -------------------------------------------------------------------------- */
esp_err_t offline_cache_download(void)
{
    s_resp_len = 0;
    memset(s_resp_buf, 0, sizeof(s_resp_buf));

    esp_http_client_config_t config = {
        .url           = OFFLINE_LIST_URL,
        .method        = HTTP_METHOD_POST,
        .event_handler = http_event_handler,
        .timeout_ms    = 10000,
    };

    esp_http_client_handle_t client = esp_http_client_init(&config);
    if (!client) return ESP_FAIL;

    esp_http_client_set_header(client, "Content-Type", "application/json");

    /* Envia o device_id para o servidor filtrar a lista */
    char body[64];
    snprintf(body, sizeof(body), "{\"device_id\": %d }", system_state_get_device_id());
    esp_http_client_set_post_field(client, body, strlen(body));

    esp_err_t err = esp_http_client_perform(client);
    int status    = (err == ESP_OK) ? esp_http_client_get_status_code(client) : 0;
    esp_http_client_cleanup(client);

    if (err != ESP_OK || status != 200) {
        ESP_LOGE(TAG, "HTTP error (err=%s, status=%d)", esp_err_to_name(err), status);
        return ESP_FAIL;
    }

    /* Parsing do JSON recebido */
    cJSON *root = cJSON_Parse(s_resp_buf);
    if (!root || !cJSON_IsArray(root)) {
        ESP_LOGE(TAG, "Invalid JSON");
        if (root) cJSON_Delete(root);
        return ESP_FAIL;
    }

    s_card_count = 0;
    int total = cJSON_GetArraySize(root);

    for (int i = 0; i < total && i < MAX_OFFLINE_CARDS; i++) {
        cJSON *item   = cJSON_GetArrayItem(root, i);
        cJSON *uid    = cJSON_GetObjectItem(item, "uid");
        cJSON *unlock = cJSON_GetObjectItem(item, "unlock_time");
        cJSON *did    = cJSON_GetObjectItem(item, "drawer_id");

        if (!cJSON_IsString(uid) || !cJSON_IsNumber(unlock)) continue;

        strncpy(s_cards[s_card_count].uid, uid->valuestring, sizeof(s_cards[s_card_count].uid) - 1);
        s_cards[s_card_count].unlock_time = (uint32_t)unlock->valueint;
        /* drawer_id = 0 significa "qualquer gaveta" (campo ausente ou explicitamente 0) */
        s_cards[s_card_count].drawer_id = cJSON_IsNumber(did) ? did->valueint : 0;
        s_card_count++;
    }

    cJSON_Delete(root);
    ESP_LOGI(TAG, "Offline cache loaded: %d cards", s_card_count);
    return ESP_OK;
}

/* --------------------------------------------------------------------------
 * offline_cache_check_access
 *
 * Verifica se o uid tem acesso à gaveta drawer_id na cache local.
 * Um drawer_id = 0 na cache significa acesso a qualquer gaveta.
 * Preenche unlock_time com o tempo de abertura se o acesso for concedido.
 * -------------------------------------------------------------------------- */
bool offline_cache_check_access(const char *uid, int drawer_id, uint32_t *unlock_time)
{
    for (int i = 0; i < s_card_count; i++) {
        if (strcmp(uid, s_cards[i].uid) != 0) continue;
        /* drawer_id == 0 na cache significa acesso a qualquer gaveta */
        if (s_cards[i].drawer_id != 0 && s_cards[i].drawer_id != drawer_id) continue;
        *unlock_time = s_cards[i].unlock_time;
        return true;
    }
    return false;
}

/* --------------------------------------------------------------------------
 * offline_cache_count
 *
 * Retorna o número de entradas actualmente na cache.
 * -------------------------------------------------------------------------- */
int offline_cache_count(void)
{
    return s_card_count;
}
