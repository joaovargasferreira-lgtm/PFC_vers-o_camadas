/*
 * lock.h
 *
 * Interface pública do módulo de controlo das fechaduras electromagnéticas.
 */

#pragma once

#include "esp_err.h"
#include <stdbool.h>
#include <stdint.h>

/* Número total de fechaduras suportadas */
#define LOCK_COUNT 5

/* Pinos GPIO de cada fechadura (ajustar conforme a ligação física) */
#define LOCK_1_GPIO_PIN 13
#define LOCK_2_GPIO_PIN 25
#define LOCK_3_GPIO_PIN 26
#define LOCK_4_GPIO_PIN 32
#define LOCK_5_GPIO_PIN 33

/* --------------------------------------------------------------------------
 * Funções públicas
 * -------------------------------------------------------------------------- */

/* Inicializa os GPIOs e timers de todas as fechaduras */
esp_err_t lock_init(void);

/* Abre a fechadura da gaveta drawer_id por timeout_ms milissegundos */
void lock_open(int drawer_id, uint32_t timeout_ms);

/* Retorna true se qualquer fechadura estiver aberta */
bool lock_is_open(void);

/* Retorna true se a fechadura da gaveta drawer_id estiver aberta */
bool lock_is_drawer_open(int drawer_id);
