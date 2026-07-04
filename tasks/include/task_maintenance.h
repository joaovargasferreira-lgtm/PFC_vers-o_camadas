/*
 * task_maintenance.h
 *
 * Interface pública da tarefa de manutenção periódica.
 */

#pragma once

#include "esp_err.h"

/* --------------------------------------------------------------------------
 * Funções públicas
 * -------------------------------------------------------------------------- */

/* Cria e arranca a tarefa de manutenção (NTP + cache offline a cada 24h) */
esp_err_t task_maintenance_start(void);
