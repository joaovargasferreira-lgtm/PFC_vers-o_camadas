/*
 * offline_log.h
 *
 * Interface pública do módulo de log offline.
 * Grava eventos em ficheiro no SD quando a API está inacessível.
 */

#pragma once

#include "esp_err.h"

/* --------------------------------------------------------------------------
 * Funções públicas
 * -------------------------------------------------------------------------- */

/* Inicializa o mutex de acesso ao ficheiro */
esp_err_t offline_log_init(void);

/* Acrescenta um evento ao ficheiro offline; drawer=0 se não aplicável */
esp_err_t offline_log_add(const char *tipo, const char *uid, int drawer);
