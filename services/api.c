/*
 * api.c
 *
 * Comunicação com a API REST do servidor.
 * Fornece duas operações:
 *   - api_check_access  : verifica se um cartão NFC tem acesso a uma gaveta
 *   - api_send_event    : envia um evento (alarme, porta, cartão) para o servidor
 * Ambas usam HTTP POST com payload JSON.
 */

#include "api.h"
#include "esp_log.h"
#include "esp_http_client.h"
#include "cJSON.h"
#include "wifi.h"
#include <stdbool.h>

/* valores default do servidor, configurado pelo MenuSelect*/
#ifndef CONFIG_SERVER_API_IP_PORT
#define CONFIG_SERVER_API_IP_PORT "192.168.1.31:5000"
#endif

static const char *TAG = "API";

/* URL base da API */
#define API_URL "http://" CONFIG_SERVER_API_IP_PORT "/api/armario/access"

/* Buffer interno para acumular a resposta HTTP */
typedef struct {
    char buffer[256];
    int  len;
} api_buffer_t;

/* --------------------------------------------------------------------------
 * http_event_handler
 *
 * Callback do cliente HTTP — acumula os dados recebidos no buffer local.
 * -------------------------------------------------------------------------- */
static esp_err_t http_event_handler(esp_http_client_event_t *evt)
{
    api_buffer_t *buf = (api_buffer_t *)evt->user_data;
    if (evt->event_id == HTTP_EVENT_ON_DATA && buf) {
        if (buf->len + evt->data_len < (int)sizeof(buf->buffer)) {
            memcpy(buf->buffer + buf->len, evt->data, evt->data_len);
            buf->len += evt->data_len;
            buf->buffer[buf->len] = '\0';
        }
    }
    return ESP_OK;
}

/* --------------------------------------------------------------------------
 * api_check_access
 *
 * Envia um pedido de verificação de acesso ao servidor para o uid e gaveta
 * indicados. Preenche a estrutura response com o resultado.
 * Retorna ESP_OK se a comunicação e parsing foram bem sucedidos.
 * -------------------------------------------------------------------------- */
esp_err_t api_check_access(api_response_t *response, const char *uid_str, int drawer_id, int device_id)
{
    if (!response) return ESP_ERR_INVALID_ARG;
    memset(response, 0, sizeof(api_response_t));

    char datetime[30] = {0};
    wifi_get_current_datetime(datetime, sizeof(datetime));

    /* Construção do payload JSON */
    cJSON *root = cJSON_CreateObject();
    cJSON_AddNumberToObject(root, "device_id", device_id);
    cJSON_AddStringToObject(root, "tipo",      "r");
    cJSON_AddStringToObject(root, "uid",       uid_str);
    cJSON_AddNumberToObject(root, "drawer_id", drawer_id);
    cJSON_AddStringToObject(root, "timestamp", datetime);

    char *json_str = cJSON_PrintUnformatted(root);
    cJSON_Delete(root);
    if (!json_str) return ESP_ERR_NO_MEM;

    api_buffer_t local_buf = {.len = 0};
    esp_http_client_config_t config = {
        .url            = API_URL,
        .method         = HTTP_METHOD_POST,
        .event_handler  = http_event_handler,
        .user_data      = &local_buf,
        .timeout_ms     = 10000,
        .buffer_size    = 1024,
        .buffer_size_tx = 1024,
    };

    esp_http_client_handle_t client = esp_http_client_init(&config);
    esp_http_client_set_header(client, "Content-Type", "application/json");
    esp_http_client_set_post_field(client, json_str, strlen(json_str));

    esp_err_t err = esp_http_client_perform(client);
    esp_err_t ret = ESP_FAIL;

    if (err == ESP_OK) {
        int status = esp_http_client_get_status_code(client);
        if (status == 200 && local_buf.len > 0) {
            ESP_LOGI(TAG, "Response: %s", local_buf.buffer);
            cJSON *resp = cJSON_Parse(local_buf.buffer);
            if (resp) {
                cJSON *acc = cJSON_GetObjectItem(resp, "access");
                cJSON *ut  = cJSON_GetObjectItem(resp, "unlock_time");
                cJSON *fl  = cJSON_GetObjectItem(resp, "tipo");
                cJSON *did = cJSON_GetObjectItem(resp, "drawer_id");

                if (cJSON_IsBool(acc))   response->access      = cJSON_IsTrue(acc);
                if (cJSON_IsNumber(ut))  response->unlock_time = (uint32_t)ut->valueint;
                if (cJSON_IsString(fl) && fl->valuestring) response->tipo = fl->valuestring[0];
                if (cJSON_IsNumber(did)) response->drawer_id   = did->valueint;
                else                     response->drawer_id   = drawer_id;

                cJSON_Delete(resp);
                ret = ESP_OK;
            }
        } else {
            ESP_LOGE(TAG, "HTTP status %d", status);
        }
    } else {
        ESP_LOGE(TAG, "HTTP perform failed: %s", esp_err_to_name(err));
    }

    esp_http_client_cleanup(client);
    free(json_str);
    return ret;
}

/* --------------------------------------------------------------------------
 * api_send_event
 *
 * Envia um evento genérico (alarme, porta, cartão) para o servidor.
 * O campo drawer_id é omitido no JSON se for 0 (não aplicável).
 * Retorna ESP_OK se o envio HTTP foi bem sucedido.
 * -------------------------------------------------------------------------- */
esp_err_t api_send_event(api_response_t *response, const char *tipo, const char *uid, const char *timestamp, int drawer_id, int device_id)
{
    /* Construção do payload JSON */
    cJSON *root = cJSON_CreateObject();
    cJSON_AddNumberToObject(root, "device_id", device_id);
    cJSON_AddStringToObject(root, "tipo",      tipo);
    cJSON_AddStringToObject(root, "uid",       uid ? uid : "");
    cJSON_AddStringToObject(root, "timestamp", timestamp);
    if (drawer_id > 0) cJSON_AddNumberToObject(root, "drawer_id", drawer_id);

    char *json_str = cJSON_PrintUnformatted(root);
    cJSON_Delete(root);
    if (!json_str) return ESP_ERR_NO_MEM;

    esp_http_client_config_t config = {
        .url        = API_URL,
        .method     = HTTP_METHOD_POST,
        .timeout_ms = 3000,
    };

    esp_http_client_handle_t client = esp_http_client_init(&config);
    esp_http_client_set_header(client, "Content-Type", "application/json");
    esp_http_client_set_post_field(client, json_str, strlen(json_str));

    esp_err_t err = esp_http_client_perform(client);
    esp_http_client_cleanup(client);
    free(json_str);

    return (err == ESP_OK) ? ESP_OK : ESP_FAIL;
}
