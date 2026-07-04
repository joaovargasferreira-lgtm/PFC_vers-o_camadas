/*
 * led.c
 *
 * Controlo do LED de estado do sistema.
 * Permite ligar/desligar e piscar o LED num pino GPIO configurável.
 */

#include "led.h"
#include "driver/gpio.h"
#include "freertos/FreeRTOS.h"
#include "freertos/task.h"

/* --------------------------------------------------------------------------
 * led_init
 *
 * Configura o GPIO do LED como saída e garante que começa desligado.
 * -------------------------------------------------------------------------- */
esp_err_t led_init(void)
{
    gpio_reset_pin(LED_GPIO_PIN);
    gpio_set_direction(LED_GPIO_PIN, GPIO_MODE_OUTPUT);
    gpio_set_level(LED_GPIO_PIN, 0);
    return ESP_OK;
}

/* --------------------------------------------------------------------------
 * led_set
 *
 * Liga (on=true) ou desliga (on=false) o LED.
 * -------------------------------------------------------------------------- */
void led_set(bool on)
{
    gpio_set_level(LED_GPIO_PIN, on ? 1 : 0);
}

/* --------------------------------------------------------------------------
 * led_blink_all
 *
 * Pisca o LED count vezes com um intervalo de delay_ms entre cada estado.
 * -------------------------------------------------------------------------- */
void led_blink_all(int count, int delay_ms)
{
    for (int i = 0; i < count; i++) {
        led_set(true);
        vTaskDelay(pdMS_TO_TICKS(delay_ms));
        led_set(false);
        vTaskDelay(pdMS_TO_TICKS(delay_ms));
    }
}
