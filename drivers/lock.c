/*
 * lock.c
 *
 * Controlo das fechaduras electromagnéticas das gavetas.
 * Cada fechadura é activada via GPIO e desactivada automaticamente
 * por um timer FreeRTOS após o tempo de abertura configurado.
 * Suporta até LOCK_COUNT fechaduras em simultâneo.
 */

#include "lock.h"
#include "driver/gpio.h"
#include "freertos/FreeRTOS.h"
#include "freertos/timers.h"

/* Mapeamento dos pinos GPIO para cada fechadura (índice 0-based) */
static const int s_lock_pins[LOCK_COUNT] = {
    LOCK_1_GPIO_PIN,
    LOCK_2_GPIO_PIN,
    LOCK_3_GPIO_PIN,
    LOCK_4_GPIO_PIN,
    LOCK_5_GPIO_PIN,
};

/* Handle dos timers e estado de abertura de cada fechadura */
static TimerHandle_t s_lock_timers[LOCK_COUNT];
static bool          s_lock_open[LOCK_COUNT];

/* --------------------------------------------------------------------------
 * lock_timer_callback
 *
 * Chamada pelo timer FreeRTOS quando o tempo de abertura expira.
 * Desactiva o GPIO e marca a fechadura como fechada.
 * O índice da fechadura é transportado no ID do timer.
 * -------------------------------------------------------------------------- */
static void lock_timer_callback(TimerHandle_t timer)
{
    int idx = (int)(uintptr_t)pvTimerGetTimerID(timer);
    if (idx < 0 || idx >= LOCK_COUNT) return;
    gpio_set_level(s_lock_pins[idx], 0);
    s_lock_open[idx] = false;
}

/* --------------------------------------------------------------------------
 * lock_init
 *
 * Inicializa os GPIOs de todas as fechaduras (saída, nível baixo)
 * e cria os timers de fecho automático.
 * -------------------------------------------------------------------------- */
esp_err_t lock_init(void)
{
    for (int i = 0; i < LOCK_COUNT; i++) {
        gpio_reset_pin(s_lock_pins[i]);
        gpio_set_direction(s_lock_pins[i], GPIO_MODE_OUTPUT);
        gpio_set_level(s_lock_pins[i], 0);
        s_lock_open[i] = false;

        /* O ID do timer guarda o índice para identificação no callback */
        s_lock_timers[i] = xTimerCreate("lock_timer", pdMS_TO_TICKS(1000), pdFALSE, (void *)(uintptr_t)i, lock_timer_callback);
        if (!s_lock_timers[i]) return ESP_FAIL;
    }
    return ESP_OK;
}

/* --------------------------------------------------------------------------
 * lock_open
 *
 * Abre a fechadura da gaveta drawer_id (1-based) por timeout_ms milissegundos.
 * -------------------------------------------------------------------------- */
void lock_open(int drawer_id, uint32_t timeout_ms)
{
    int idx = drawer_id - 1;   /* converte de 1-based para 0-based */
    if (idx < 0 || idx >= LOCK_COUNT) return;

    gpio_set_level(s_lock_pins[idx], 1);
    s_lock_open[idx] = true;

    xTimerStop(s_lock_timers[idx], 0);
    xTimerChangePeriod(s_lock_timers[idx], pdMS_TO_TICKS(timeout_ms), 0);
    xTimerStart(s_lock_timers[idx], 0);
}

/* --------------------------------------------------------------------------
 * lock_is_open
 *
 * Retorna true se qualquer fechadura estiver aberta.
 * -------------------------------------------------------------------------- */
bool lock_is_open(void)
{
    for (int i = 0; i < LOCK_COUNT; i++) {
        if (s_lock_open[i]) return true;
    }
    return false;
}

/* --------------------------------------------------------------------------
 * lock_is_drawer_open
 *
 * Retorna true se a fechadura da gaveta drawer_id (1-based) estiver aberta.
 * -------------------------------------------------------------------------- */
bool lock_is_drawer_open(int drawer_id)
{
    int idx = drawer_id - 1;
    if (idx < 0 || idx >= LOCK_COUNT) return false;
    return s_lock_open[idx];
}
