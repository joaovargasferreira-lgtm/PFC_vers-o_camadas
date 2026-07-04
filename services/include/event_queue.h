/*
 * event_queue.h
 *
 * Interface pública da fila de eventos assíncrona.
 * Permite colocar eventos de qualquer tarefa para envio assíncrono ao servidor.
 */

#pragma once

#include "esp_err.h"
#include <stdbool.h>

/* Tipos de eventos suportados pelo sistema */
typedef enum {
    EVENT_ALARM_START,      /* b - alarme activado */
    EVENT_ALARM_CLEAR,      /* v - alarme desactivado */
    EVENT_DOOR_OPEN,        /* k - gaveta aberta */
    EVENT_DOOR_CLOSED,      /* i - gaveta fechada */
    EVENT_DOOR_ALARM,       /* u - gaveta aberta demasiado tempo */
    EVENT_EXPIRED_CARD,     /* e - cartão expirado */
    EVENT_UNKNOWN_CARD,     /* f - cartão desconhecido */
    EVENT_OFFLINE_GRANTED,  /* y - acesso concedido em modo offline */
    EVENT_OFFLINE_DENIED,   /* n - acesso negado em modo offline */
} event_type_t;

/* --------------------------------------------------------------------------
 * Funções públicas
 * -------------------------------------------------------------------------- */

/* Inicializa a fila e arranca a tarefa processadora */
esp_err_t event_queue_init(void);

/* Coloca um evento (por enum) na fila */
esp_err_t event_queue_send(event_type_t type, const char *uid, const char *timestamp, int drawer_id, int device_id);

/* Coloca um evento (por string de tipo) na fila */
esp_err_t event_queue_send_str(const char *tipo_str, const char *uid, const char *timestamp, int drawer_id, int device_id);