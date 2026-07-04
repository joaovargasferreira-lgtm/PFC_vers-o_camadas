/*
 * nfc.h
 *
 * Interface pública do módulo NFC.
 * Suporta leitura de cartões ISO 14443A e registos de texto NDEF
 * via leitor PN532 em modo UART (HSU).
 */

#pragma once

#include "esp_err.h"
#include <stdbool.h>
#include <stdint.h>
#include "pn532.h"

/* Pinos UART */
#define PN532_RX  16
#define PN532_TX  17

/* Reset do PN532, utilizado para sinalizar que o PN532 não está ligado */
#define PN532_RST  GPIO_NUM_NC

/* Estrutura que representa um cartão NFC lido */
typedef struct {
    uint8_t uid[7];      /* UID do cartão (até 7 bytes para ISO 14443A) */
    uint8_t uid_length;  /* Comprimento efectivo do UID em bytes */
} nfc_card_t;

/* --------------------------------------------------------------------------
 * Funções públicas
 * -------------------------------------------------------------------------- */

/* Inicializa o leitor PN532 */
esp_err_t nfc_init(void);

/* Aguarda e lê um cartão; retorna true se detectado dentro do timeout */
bool nfc_read_card(nfc_card_t *card, uint32_t timeout_ms);

/* Converte o UID binário para string hexadecimal */
void nfc_uid_to_string(const nfc_card_t *card, char *out_str);

/* Lê e descodifica o texto NDEF do cartão; retorna true se bem sucedido */
bool nfc_read_text(char *out_text, size_t max_len);
