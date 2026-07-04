/*
 * led.h
 *
 * Interface pública do módulo de controlo do LED de estado.
 */

#pragma once

#include "esp_err.h"
#include <stdbool.h>

/* Pino GPIO do LED de estado */
#define LED_GPIO_PIN 14

/* --------------------------------------------------------------------------
 * Funções públicas
 * -------------------------------------------------------------------------- */

/* Inicializa o GPIO do LED */
esp_err_t led_init(void);

/* Liga ou desliga o LED */
void led_set(bool on);

/* Pisca o LED count vezes com intervalo de delay_ms */
void led_blink_all(int count, int delay_ms);
