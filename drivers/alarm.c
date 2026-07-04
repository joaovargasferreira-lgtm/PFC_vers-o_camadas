/*
 * alarm.c
 *
 * Gestão do alarme sonoro/visual do sistema.
 * Controla dois tipos de alarme:
 *   - Alarme por tentativas inválidas (cartão desconhecido/expirado)
 *   - Alarme de porta aberta demasiado tempo
 * Ambos partilham a mesma saída GPIO e o mesmo flag s_alarm_active.
 */

#include "alarm.h"
#include "esp_log.h"
#include "driver/gpio.h"
#include "freertos/FreeRTOS.h"
#include "freertos/timers.h"
#include "freertos/semphr.h"
#include "api.h"
#include "offline_log.h"
#include "wifi.h"
#include "system_state.h"
#include "event_queue.h"
#include "driver/ledc.h"

/* LEDC (PWM) configuração para o buzzer passivo no ALARM_GPIO_PIN */
#define BUZZER_GPIO ALARM_GPIO_PIN
#define LEDC_TIMER LEDC_TIMER_0
#define LEDC_MODE LEDC_LOW_SPEED_MODE
#define LEDC_CHANNEL LEDC_CHANNEL_0
#define LEDC_RESOLUTION LEDC_TIMER_10_BIT /* 10-bit duty (0-1023) */
#define BUZZER_FREQ_HZ 2000               /* 2 kHz – loud and annoying alarm tone */

/* Número máximo de tentativas inválidas antes de activar o alarme */
#define INVALID_LIMIT 3
/* Janela de tempo em que as tentativas inválidas são contabilizadas (ms) */
#define INVALID_WINDOW_MS 30000
/* Duração padrão do alarme (ms) */
#define ALARM_TIME_MS 10000

static const char *TAG = "ALARM";

/* Handle do timer de desactivação automática do alarme */
static TimerHandle_t s_alarm_timer;

/* Flags de estado dos dois tipos de alarme */
static bool s_alarm_active = false;  /* alarme global activo */
static bool s_invalid_alarm = false; /* alarme por tentativas inválidas */
static bool s_door_alarm = false;    /* alarme por porta aberta */

/* Contador e timestamp da primeira tentativa inválida na janela actual */
static int s_invalid_count = 0;
static TickType_t s_first_invalid = 0;

/* Mutex para proteção do estado partilhado entre tarefas */
static SemaphoreHandle_t s_mutex = NULL;

/* Funções auxiliares de lock/unlock do mutex */
static void lock_m(void)
{
    if (s_mutex)
        xSemaphoreTake(s_mutex, portMAX_DELAY);
}
static void unlock_m(void)
{
    if (s_mutex)
        xSemaphoreGive(s_mutex);
}

/* --------------------------------------------------------------------------
 * buzzer_start
 *
 * Inicia o som do buzzer com 50% de duty cycle
 * -------------------------------------------------------------------------- */
static void buzzer_start(void)
{
    /* Define a frequencia */
    ledc_set_freq(LEDC_MODE, LEDC_TIMER, BUZZER_FREQ_HZ);
    /* Define 50% duty (volume maximo para um buzzer passivo) */
    uint32_t duty = (1 << LEDC_RESOLUTION) / 2;
    ledc_set_duty(LEDC_MODE, LEDC_CHANNEL, duty);
    ledc_update_duty(LEDC_MODE, LEDC_CHANNEL);
}

/* --------------------------------------------------------------------------
 * buzzer_stop
 *
 * Desliga o som do buzzer (0% duty)
 * -------------------------------------------------------------------------- */
static void buzzer_stop(void)
{
    ledc_set_duty(LEDC_MODE, LEDC_CHANNEL, 0);
    ledc_update_duty(LEDC_MODE, LEDC_CHANNEL);
}

/* --------------------------------------------------------------------------
 * update_alarm_output
 *
 * Recalcula o estado combinado dos dois alarmes e actualiza o GPIO
 * e o estado global do sistema.
 * -------------------------------------------------------------------------- */
static void update_alarm_output(void)
{
    lock_m();
    bool active = s_door_alarm || s_invalid_alarm;
    unlock_m();

    // gpio_set_level(ALARM_GPIO_PIN, active ? 1 : 0);

    /* Instead of gpio_set_level, control the buzzer */
    if (active)
    {
        buzzer_start();
    }
    else
    {
        buzzer_stop();
    }

    lock_m();
    s_alarm_active = active;
    unlock_m();

    system_state_set_alarm(active);
}

/* --------------------------------------------------------------------------
 * alarm_timer_callback
 *
 * Chamada pelo timer FreeRTOS quando o alarme por tentativas inválidas expira.
 * Desactiva o alarme inválido e envia evento de fim de alarme se não houver
 * alarme de porta activo.
 * -------------------------------------------------------------------------- */
static void alarm_timer_callback(TimerHandle_t timer)
{
    lock_m();
    s_invalid_alarm = false;
    unlock_m();

    update_alarm_output();

    lock_m();
    bool door_alarm = s_door_alarm;
    unlock_m();

    if (!door_alarm)
    {
        char datetime[32];
        wifi_get_current_datetime(datetime, sizeof(datetime));
        /* Eventos de alarme não são específicos de uma gaveta → drawer_id = 0 */
        event_queue_send(EVENT_ALARM_CLEAR, "", datetime, 0, system_state_get_device_id());
    }
}
 
/* --------------------------------------------------------------------------
 * alarm_init
 *
 * Inicializa o mutex, o GPIO do alarme e o timer de desactivação.
 * -------------------------------------------------------------------------- */
esp_err_t alarm_init(void)
{
    s_mutex = xSemaphoreCreateMutex();
    if (!s_mutex)
        return ESP_ERR_NO_MEM;

    /* Configurar LEDC timer para o Buzzer */
    ledc_timer_config_t ledc_timer = {
        .speed_mode = LEDC_MODE,
        .duty_resolution = LEDC_RESOLUTION,
        .timer_num = LEDC_TIMER,
        .freq_hz = BUZZER_FREQ_HZ,
        .clk_cfg = LEDC_AUTO_CLK};
    ESP_ERROR_CHECK(ledc_timer_config(&ledc_timer));

    /* Configurar o canal LEDC e ligar ao pino GPIO12 */
    ledc_channel_config_t ledc_channel = {
        .gpio_num = BUZZER_GPIO,
        .speed_mode = LEDC_MODE,
        .channel = LEDC_CHANNEL,
        .intr_type = LEDC_INTR_DISABLE,
        .timer_sel = LEDC_TIMER,
        .duty = 0, // start silent
        .hpoint = 0};
    ESP_ERROR_CHECK(ledc_channel_config(&ledc_channel));

    gpio_set_level(ALARM_GPIO_PIN, 0);

    s_alarm_timer = xTimerCreate("alarm_timer", pdMS_TO_TICKS(ALARM_TIME_MS), pdFALSE, NULL, alarm_timer_callback);
    return (s_alarm_timer != NULL) ? ESP_OK : ESP_FAIL;
}

/* --------------------------------------------------------------------------
 * alarm_activate
 *
 * Activa o alarme por tentativas inválidas durante duration_ms milissegundos
 * e envia o evento de início de alarme para a fila.
 * -------------------------------------------------------------------------- */
void alarm_activate(uint32_t duration_ms)
{
    lock_m();
    s_invalid_alarm = true;
    unlock_m();
    update_alarm_output();

    char datetime[32];
    wifi_get_current_datetime(datetime, sizeof(datetime));
    event_queue_send(EVENT_ALARM_START, "", datetime, 0, system_state_get_device_id());

    xTimerStop(s_alarm_timer, 0);
    xTimerChangePeriod(s_alarm_timer, pdMS_TO_TICKS(duration_ms), 0);
    xTimerStart(s_alarm_timer, 0);
}

/* --------------------------------------------------------------------------
 * alarm_register_invalid
 *
 * Regista uma tentativa de acesso inválida. Se o limite de tentativas for
 * atingido dentro da janela temporal, activa o alarme.
 * -------------------------------------------------------------------------- */
void alarm_register_invalid(void)
{
    TickType_t now = xTaskGetTickCount();

    lock_m();
    if (s_invalid_count == 0)
        s_first_invalid = now;

    /* Reinicia o contador se a janela temporal expirou */
    if (pdTICKS_TO_MS(now - s_first_invalid) > INVALID_WINDOW_MS)
    {
        s_invalid_count = 0;
        s_first_invalid = now;
    }
    s_invalid_count++;
    int count = s_invalid_count;
    unlock_m();

    if (count >= INVALID_LIMIT)
    {
        alarm_activate(ALARM_TIME_MS);
        lock_m();
        s_invalid_count = 0;
        unlock_m();
    }
}

/* --------------------------------------------------------------------------
 * alarm_reset_counter
 *
 * Reinicia o contador de tentativas inválidas (chamado após acesso válido).
 * -------------------------------------------------------------------------- */
void alarm_reset_counter(void)
{
    lock_m();
    s_invalid_count = 0;
    unlock_m();
}

/* --------------------------------------------------------------------------
 * alarm_is_active
 *
 * Retorna true se o alarme estiver activo (qualquer tipo).
 * -------------------------------------------------------------------------- */
bool alarm_is_active(void)
{
    lock_m();
    bool active = s_alarm_active;
    unlock_m();
    return active;
}

/* --------------------------------------------------------------------------
 * alarm_set_door
 *
 * Activa ou desactiva o alarme de porta aberta. Se o alarme foi desactivado,
 * regista o evento no log.
 * -------------------------------------------------------------------------- */
void alarm_set_door(bool active)
{
    lock_m();
    bool previous = s_door_alarm;
    s_door_alarm = active;
    unlock_m();

    update_alarm_output();

    if (previous && !active)
    {
        ESP_LOGI(TAG, "Door alarm cleared");
    }
}
