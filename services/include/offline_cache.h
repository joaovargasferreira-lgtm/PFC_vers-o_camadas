/*
 * offline_cache.h
 *
 * Interface pública da cache de acessos offline.
 * Armazena em RAM a lista de cartões autorizados descarregada do servidor.
 */

#pragma once

#include "esp_err.h"
#include <stdbool.h>
#include <stdint.h>

/* Número máximo de cartões na cache offline */
#define MAX_OFFLINE_CARDS 200

/* Registo de um cartão autorizado na cache */
typedef struct {
    char     uid[32];       /* UID do cartão em formato hexadecimal */
    uint32_t unlock_time;   /* Tempo de abertura da fechadura em ms */
    int      drawer_id;     /* Gaveta autorizada; 0 = qualquer gaveta */
} offline_access_t;

/* --------------------------------------------------------------------------
 * Funções públicas
 * -------------------------------------------------------------------------- */

/* Inicializa (limpa) a cache */
esp_err_t offline_cache_init(void);

/* Descarrega a lista de acessos do servidor e preenche a cache */
esp_err_t offline_cache_download(void);

/* Verifica se o uid tem acesso à gaveta; preenche unlock_time se autorizado */
bool offline_cache_check_access(const char *uid, int drawer_id, uint32_t *unlock_time);

/* Retorna o número de entradas na cache */
int offline_cache_count(void);
