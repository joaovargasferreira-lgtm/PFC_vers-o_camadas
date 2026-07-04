#include "task_door_sensor.h"

#include "door_sensor.h"
#include "alarm.h"
#include "offline_log.h"
#include "wifi.h"
#include "event_queue.h"
#include "system_state.h"

#include "esp_log.h"
#include "freertos/FreeRTOS.h"
#include "freertos/task.h"

#define TAG "TASK_DOOR_SENSOR"

/* Tempo máximo que uma gaveta pode ficar aberta antes de ativar o alarme */
#define DOOR_OPEN_THRESHOLD_MS  20000

/* Tempo de debounce para filtrar leituras instáveis */
#define DEBOUNCE_MS             50

/* Intervalo de polling dos sensores */
#define POLL_MS                 200

/* Estado atual de cada gaveta */
static bool s_door_open[DOOR_SENSOR_COUNT] = {false};

/* Indica se o alarme já foi enviado para cada gaveta */
static bool s_alarm_sent[DOOR_SENSOR_COUNT] = {false};

/* Instante em que cada gaveta foi aberta */
static TickType_t s_open_start[DOOR_SENSOR_COUNT] = {0};

/* Número de gavetas que podem disparar alarme */
static int s_active_doors = DOOR_SENSOR_COUNT;

/* --------------------------------------------------------------------------
 * queue_door_event
 *
 * Envia um evento de gaveta para a fila de eventos.
 * Se a fila estiver cheia, guarda o evento no log offline.
 * -------------------------------------------------------------------------- */
static void queue_door_event(event_type_t type, int drawer_id)
{
    char datetime[32];

    wifi_get_current_datetime(datetime, sizeof(datetime));

    if (event_queue_send(type, "", datetime, drawer_id, system_state_get_device_id()) != ESP_OK) {
        const char *tipo_str = NULL;

        switch (type) {
            case EVENT_DOOR_OPEN:
                tipo_str = "k";
                break;

            case EVENT_DOOR_CLOSED:
                tipo_str = "i";
                break;

            case EVENT_DOOR_ALARM:
                tipo_str = "u";
                break;

            default:
                return;
        }

        offline_log_add(tipo_str, "", 0);
        ESP_LOGW(TAG, "Door event drawer=%d saved offline", drawer_id);
    }
}

/* --------------------------------------------------------------------------
 * read_door_with_debounce
 *
 * Lê o estado de uma gaveta com debounce simples.
 * Só aceita a mudança se o novo estado se mantiver após DEBOUNCE_MS.
 * -------------------------------------------------------------------------- */
static bool read_door_with_debounce(int drawer_id, bool previous_state)
{
    bool current_state = door_is_open(drawer_id);

    if (current_state != previous_state) {
        vTaskDelay(pdMS_TO_TICKS(DEBOUNCE_MS));

        current_state = door_is_open(drawer_id);

        if (current_state != previous_state) {
            return current_state;
        }

        return previous_state;
    }

    return current_state;
}

/* --------------------------------------------------------------------------
 * handle_door_open
 *
 * Trata a transição fechada -> aberta.
 * -------------------------------------------------------------------------- */
static void handle_door_open(int drawer_id)
{
    int index = drawer_id - 1;

    ESP_LOGI(TAG, "Drawer %d opened", drawer_id);

    queue_door_event(EVENT_DOOR_OPEN, drawer_id);

    s_open_start[index] = xTaskGetTickCount();
    s_alarm_sent[index] = false;
}

/* --------------------------------------------------------------------------
 * handle_door_closed
 *
 * Trata a transição aberta -> fechada.
 * -------------------------------------------------------------------------- */
static void handle_door_closed(int drawer_id, bool alarm_enabled)
{
    int index = drawer_id - 1;

    ESP_LOGI(TAG, "Drawer %d closed", drawer_id);

    queue_door_event(EVENT_DOOR_CLOSED, drawer_id);

    if (alarm_enabled) {
        alarm_set_door(false);
    }

    s_open_start[index] = 0;
    s_alarm_sent[index] = false;
}

/* --------------------------------------------------------------------------
 * handle_door_alarm
 *
 * Verifica se uma gaveta está aberta há demasiado tempo.
 * Se sim, envia evento de alarme e ativa o alarme.
 * -------------------------------------------------------------------------- */
static void handle_door_alarm(int drawer_id)
{
    int index = drawer_id - 1;

    if (s_alarm_sent[index]) {
        return;
    }

    TickType_t now = xTaskGetTickCount();
    uint32_t open_ms = pdTICKS_TO_MS(now - s_open_start[index]);

    if (open_ms >= DOOR_OPEN_THRESHOLD_MS) {
        ESP_LOGW(TAG, "Drawer %d alarm", drawer_id);

        queue_door_event(EVENT_DOOR_ALARM, drawer_id);
        alarm_set_door(true);

        s_alarm_sent[index] = true;
    }
}

/* --------------------------------------------------------------------------
 * task_door_sensor
 *
 * Task FreeRTOS que monitoriza os sensores das gavetas.
 * A lógica de baixo nível fica no módulo door_sensor.
 * Esta task apenas trata da lógica temporal, eventos e alarmes.
 * -------------------------------------------------------------------------- */
static void task_door_sensor(void *pvParameters)
{
    door_sensor_init();

    for (int drawer_id = 1; drawer_id <= DOOR_SENSOR_COUNT; drawer_id++) {
        int index = drawer_id - 1;

        s_door_open[index] = door_is_open(drawer_id);

        if (s_door_open[index]) {
            s_open_start[index] = xTaskGetTickCount();
        }
    }

    while (1) {
        for (int drawer_id = 1; drawer_id <= DOOR_SENSOR_COUNT; drawer_id++) {
            int index = drawer_id - 1;

            bool alarm_enabled = drawer_id <= s_active_doors;
            bool previous_state = s_door_open[index];
            bool current_state = read_door_with_debounce(drawer_id, previous_state);

            if (!previous_state && current_state) {
                handle_door_open(drawer_id);
            }

            if (previous_state && !current_state) {
                handle_door_closed(drawer_id, alarm_enabled);
            }

            s_door_open[index] = current_state;

            if (current_state && alarm_enabled) {
                handle_door_alarm(drawer_id);
            }
        }

        vTaskDelay(pdMS_TO_TICKS(POLL_MS));
    }
}

/* --------------------------------------------------------------------------
 * task_door_sensor_start
 *
 * Arranca a task de monitorização dos sensores.
 * -------------------------------------------------------------------------- */
void task_door_sensor_start(int active_doors)
{
    if (active_doors < 1) {
        active_doors = 1;
    }

    if (active_doors > DOOR_SENSOR_COUNT) {
        active_doors = DOOR_SENSOR_COUNT;
    }

    s_active_doors = active_doors;

    xTaskCreate(
        task_door_sensor,
        "task_door_sensor",
        4096,
        NULL,
        3,
        NULL
    );
}