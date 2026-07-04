/*
 * setup.h
 *
 * Interface pública do assistente de configuração inicial.
 * Reúne o resultado das três fases (Wi-Fi, ID do armário, gavetas).
 */

#pragma once

#include "esp_err.h"

/* Estrutura com o resultado da configuração inicial */
typedef struct {
    char ssid[33];      /* SSID da rede Wi-Fi seleccionada */
    char password[65];  /* Password da rede Wi-Fi */
    int  device_id;     /* ID do armário (1-99) */
    int  doors;         /* Número de gavetas activas (1-5) */
} setup_result_t;

/* --------------------------------------------------------------------------
 * Funções públicas
 * -------------------------------------------------------------------------- */

/* Executa as três fases de configuração e preenche cfg; bloqueia até concluir */
esp_err_t setup_run(setup_result_t *cfg);
