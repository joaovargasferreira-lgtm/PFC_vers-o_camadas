/*
 * sync_manager.h
 *
 * Interface pública do módulo de sincronização offline.
 * Processa o ficheiro de log offline e reenvia os eventos ao servidor.
 */

#pragma once

#include "esp_err.h"

/* --------------------------------------------------------------------------
 * Funções públicas
 * -------------------------------------------------------------------------- */

/* Lê o ficheiro offline.txt e reencaminha os eventos para a fila de envio */
esp_err_t sync_manager_upload_pending(void);

/* Versão anterior — mantida por compatibilidade (usa strtok) */
esp_err_t sync_manager_upload_pending_old(void);
