/*
 * api.h
 *
 * Interface pública do módulo de comunicação com a API REST.
 * Declara as funções de verificação de acesso e envio de eventos.
 */

#pragma once

#include "esp_err.h"
#include <stdint.h>
#include <stdbool.h>

/* Resposta da API ao pedido de acesso ou evento */
typedef struct {
    bool     access;       /* true se o acesso foi autorizado */
    uint32_t unlock_time;  /* tempo de abertura da fechadura em ms */
    char     tipo;         /* tipo do evento devolvido pelo servidor */
    int      drawer_id;    /* identificador da gaveta */
} api_response_t;

/* --------------------------------------------------------------------------
 * Funções públicas
 * -------------------------------------------------------------------------- */

/* Verifica se o uid tem acesso à gaveta drawer_id no dispositivo device_id */
esp_err_t api_check_access(api_response_t *response, const char *uid_str, int drawer_id, int device_id);

/* Envia um evento genérico para o servidor */
esp_err_t api_send_event(api_response_t *response, const char *tipo, const char *uid, const char *timestamp, int drawer_id, int device_id);
