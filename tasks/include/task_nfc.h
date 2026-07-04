/*
 * task_nfc.h
 *
 * Interface pública da tarefa de leitura NFC e controlo de acesso.
 */

#pragma once

#include "esp_err.h"

/* --------------------------------------------------------------------------
 * Funções públicas
 * -------------------------------------------------------------------------- */

/* Define o número de gavetas disponíveis para selecção (1-5) */
void task_nfc_set_doors(int num_doors);

/* Cria e arranca a tarefa de leitura NFC */
esp_err_t task_nfc_start(void);
