/*
 * alarm.h
 *
 * Interface pública do módulo de alarme.
 * Gere o alarme sonoro/visual por tentativas inválidas e por porta aberta.
 */

#pragma once

#include "esp_err.h"
#include <stdbool.h>
#include <stdint.h>

/* Pino GPIO ligado ao dispositivo de alarme (buzzer/relé) */
#define ALARM_GPIO_PIN 12

/* --------------------------------------------------------------------------
 * Funções públicas
 * -------------------------------------------------------------------------- */

/* Inicializa GPIO, mutex e timer do alarme */
esp_err_t alarm_init(void);

/* Activa o alarme por duration_ms milissegundos */
void alarm_activate(uint32_t duration_ms);

/* Regista uma tentativa de acesso inválida; activa o alarme se atingir o limite */
void alarm_register_invalid(void);

/* Reinicia o contador de tentativas inválidas */
void alarm_reset_counter(void);

/* Retorna true se o alarme estiver activo */
bool alarm_is_active(void);

/* Activa ou desactiva o alarme de porta aberta */
void alarm_set_door(bool active);
