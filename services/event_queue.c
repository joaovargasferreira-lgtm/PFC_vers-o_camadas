/*
 * event_queue.c
 *
 * Fila de eventos assíncrona para envio de ocorrências ao servidor.
 * Os eventos são produzidos por várias tarefas (NFC, sensor de porta, alarme)
 * e consumidos por uma tarefa dedicada que os envia via API REST.
 * Se o envio falhar, o evento é guardado no log offline.
 */

#include "event_queue.h"
#include "freertos/FreeRTOS.h"
#include "freertos/queue.h"
#include "freertos/task.h"
#include "api.h"
#include "wifi.h"
#include "esp_log.h"
#include <string.h>
#include "offline_log.h"

#define TAG       "EVENT_QUEUE"
/* Capacidade máxima da fila de eventos */
#define QUEUE_LEN  20

/* Estrutura interna de uma mensagem na fila */
typedef struct {
    char tipo_str[3];   /* código do tipo: "b","v","k","i","u","e","f","y","n" */
    char uid[32];       /* UID do cartão NFC (pode estar vazio) */
    char timestamp[32]; /* data/hora do evento */
    int  drawer_id;     /* identificador da gaveta; 0 = não aplicável */
    int  device_id;     /* identificador do dispositivo (armário) */
} event_msg_t;

static QueueHandle_t s_queue = NULL;

/* --------------------------------------------------------------------------
 * event_type_to_string
 *
 * Converte o enum event_type_t para o código string usado pela API.
 * -------------------------------------------------------------------------- */
static const char *event_type_to_string(event_type_t type)
{
    switch (type) {
        case EVENT_ALARM_START:     return "b";
        case EVENT_ALARM_CLEAR:     return "v";
        case EVENT_DOOR_OPEN:       return "k";
        case EVENT_DOOR_CLOSED:     return "i";
        case EVENT_DOOR_ALARM:      return "u";
        case EVENT_EXPIRED_CARD:    return "e";
        case EVENT_UNKNOWN_CARD:    return "f";
        case EVENT_OFFLINE_GRANTED: return "y";
        case EVENT_OFFLINE_DENIED:  return "n";
        default:                    return "";
    }
}

/* --------------------------------------------------------------------------
 * event_processor_task
 *
 * Tarefa FreeRTOS que consome mensagens da fila e as envia ao servidor.
 * Se não houver timestamp, obtém a hora actual via Wi-Fi.
 * Em caso de falha no envio, guarda o evento no log offline.
 * -------------------------------------------------------------------------- */
static void event_processor_task(void *arg)
{
    event_msg_t msg;
    while (1) {
        if (xQueueReceive(s_queue, &msg, portMAX_DELAY) == pdTRUE) {
            char datetime[32];
            if (msg.timestamp[0] != '\0') {
                strcpy(datetime, msg.timestamp);
            } else {
                wifi_get_current_datetime(datetime, sizeof(datetime));
            }

            api_response_t dummy;
            esp_err_t err = api_send_event(&dummy, msg.tipo_str, msg.uid, datetime, msg.drawer_id, msg.device_id);
            if (err != ESP_OK) {
                ESP_LOGW(TAG, "Failed to send event %s drawer=%d", msg.tipo_str, msg.drawer_id);
                offline_log_add(msg.tipo_str, msg.uid, msg.drawer_id);
            } else {
                ESP_LOGD(TAG, "Event %s drawer=%d sent", msg.tipo_str, msg.drawer_id);
            }
            vTaskDelay(pdMS_TO_TICKS(100));
        }
    }
}

/* --------------------------------------------------------------------------
 * event_queue_init
 *
 * Cria a fila FreeRTOS e arranca a tarefa processadora de eventos.
 * -------------------------------------------------------------------------- */
esp_err_t event_queue_init(void)
{
    s_queue = xQueueCreate(QUEUE_LEN, sizeof(event_msg_t));
    if (!s_queue) return ESP_ERR_NO_MEM;

    BaseType_t ret = xTaskCreate(event_processor_task, "event_queue", 4096, NULL, 3, NULL);
    if (ret != pdPASS) return ESP_FAIL;

    ESP_LOGI(TAG, "Event queue initialized");
    return ESP_OK;
}

/* --------------------------------------------------------------------------
 * event_queue_send
 *
 * Coloca um evento (por enum) na fila para envio assíncrono.
 * -------------------------------------------------------------------------- */
esp_err_t event_queue_send(event_type_t type, const char *uid, const char *timestamp, int drawer_id, int device_id)
{
    const char *tipo_str = event_type_to_string(type);
    if (tipo_str[0] == '\0') return ESP_ERR_INVALID_ARG;
    return event_queue_send_str(tipo_str, uid, timestamp, drawer_id, device_id);
}

/* --------------------------------------------------------------------------
 * event_queue_send_str
 *
 * Coloca um evento (por string de tipo) na fila para envio assíncrono.
 * Retorna ESP_FAIL se a fila estiver cheia.
 * -------------------------------------------------------------------------- */
esp_err_t event_queue_send_str(const char *tipo_str, const char *uid, const char *timestamp, int drawer_id, int device_id)
{
    if (!s_queue || !tipo_str) return ESP_ERR_INVALID_STATE;

    event_msg_t msg;
    strncpy(msg.tipo_str, tipo_str, sizeof(msg.tipo_str) - 1);
    msg.tipo_str[sizeof(msg.tipo_str) - 1] = '\0';

    strncpy(msg.uid, uid ? uid : "", sizeof(msg.uid) - 1);
    msg.uid[sizeof(msg.uid) - 1] = '\0';

    if (timestamp) {
        strncpy(msg.timestamp, timestamp, sizeof(msg.timestamp) - 1);
        msg.timestamp[sizeof(msg.timestamp) - 1] = '\0';
    } else {
        msg.timestamp[0] = '\0';
    }

    msg.drawer_id = drawer_id;
    msg.device_id = device_id;

    ESP_LOGI(TAG, "QUEUED %d;%d;%s;%s;%s", msg.device_id, msg.drawer_id, msg.tipo_str, msg.uid, msg.timestamp);

    if (xQueueSend(s_queue, &msg, pdMS_TO_TICKS(100)) != pdTRUE) {
        ESP_LOGE(TAG, "Queue full, event dropped");
        return ESP_FAIL;
    }
    return ESP_OK;
}
