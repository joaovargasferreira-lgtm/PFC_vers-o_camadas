/*
 * nfc.c
 *
 * Interface com o leitor NFC PN532 via UART (modo HSU).
 * Fornece funções para inicialização, leitura de UID de cartões ISO 14443A
 * e leitura de registos de texto NDEF de tags NTAG2xx.
 */

#include "nfc.h"
#include "esp_log.h"
#include <string.h>
#include <ctype.h>
#include <stdio.h>
#include "pn532.h"
#include "pn532_driver_hsu.h"

static const char *TAG = "NFC";

static pn532_io_t pn532_io;
static bool initialized = false;

/* --------------------------------------------------------------------------
 * nfc_init
 *
 * Inicializa o driver HSU do PN532, verifica a comunicação e obtém
 * a versão do firmware. Deve ser chamado uma única vez no arranque.
 * -------------------------------------------------------------------------- */
esp_err_t nfc_init(void)
{
    if (initialized) return ESP_OK;

    ESP_LOGI(TAG, "Inicializando PN532...");

    esp_err_t err = pn532_new_driver_hsu(PN532_RX, PN532_TX, PN532_RST, GPIO_NUM_NC, UART_NUM_2, 115200, &pn532_io);
    if (err != ESP_OK) {
        ESP_LOGE(TAG, "Falha no driver HSU: %s", esp_err_to_name(err));
        return err;
    }

    err = pn532_init(&pn532_io);
    if (err != ESP_OK) {
        ESP_LOGE(TAG, "Falha no init PN532: %s", esp_err_to_name(err));
        pn532_release(&pn532_io);
        return err;
    }

    /* Verificação do firmware do PN532 */
    uint32_t version = 0;
    err = pn532_get_firmware_version(&pn532_io, &version);
    if (err != ESP_OK) {
        ESP_LOGE(TAG, "PN532 não responde");
        pn532_release(&pn532_io);
        return err;
    }

    ESP_LOGI(TAG, "PN532 encontrado (chip 5%x), firmware %d.%d",
             (unsigned)((version >> 24) & 0xFF),
             (int)((version >> 16) & 0xFF),
             (int)((version >> 8) & 0xFF));

    initialized = true;
    return ESP_OK;
}

/* --------------------------------------------------------------------------
 * nfc_read_card
 *
 * Aguarda a presença de um cartão ISO 14443A e lê o seu UID.
 * Bloqueia até timeout_ms milissegundos.
 * Retorna true se um cartão foi detectado com sucesso.
 * -------------------------------------------------------------------------- */
bool nfc_read_card(nfc_card_t *card, uint32_t timeout_ms)
{
    if (!initialized || card == NULL) return false;
    card->uid_length = 0;
    esp_err_t err = pn532_read_passive_target_id(&pn532_io, PN532_BRTY_ISO14443A_106KBPS, card->uid, &card->uid_length, timeout_ms);
    return (err == ESP_OK && card->uid_length > 0);
}

/* --------------------------------------------------------------------------
 * nfc_uid_to_string
 *
 * Converte o UID binário do cartão numa string hexadecimal sem separadores.
 * -------------------------------------------------------------------------- */
void nfc_uid_to_string(const nfc_card_t *card, char *out_str)
{
    if (!card || !out_str) {
        if (out_str) out_str[0] = '\0';
        return;
    }
    char *p = out_str;
    for (int i = 0; i < card->uid_length; i++) {
        p += sprintf(p, "%02X", card->uid[i]);
    }
}

/* --------------------------------------------------------------------------
 * nfc_read_pages
 *
 * Lê page_count páginas consecutivas (4-page burst) a partir de start_page de uma tag NTAG2xx.
 * Cada página tem 4 bytes, e retona 4 páginas de cada vez (16 bytes). Os dados são escritos em out_buffer.
 * -------------------------------------------------------------------------- */
 static esp_err_t nfc_read_pages(uint8_t start_page, uint8_t page_count, uint8_t *out_buffer, size_t out_size)
{
    if (!initialized || !out_buffer || page_count == 0) return ESP_FAIL;

    size_t offset = 0;
    uint8_t page = start_page;

    while (page < start_page + page_count) {
        if (offset + 16 > out_size) return ESP_ERR_NO_MEM;

        // Cada leitura retona 16 bytes (4 paginas), só precisa executar 2 vezes
        // Primeiro READ (obtem 4-7) e segundo READ (obtem 8-11)
        uint8_t tmp[16];
        esp_err_t err = ntag2xx_read_page(&pn532_io, page, tmp, 16);
        if (err != ESP_OK) {
            ESP_LOGE(TAG, "Failed to read page %d", page);
            return err;
        }
        memcpy(out_buffer + offset, tmp, 16);
        offset += 16;
        page += 4;
    }
    return ESP_OK;
}

/*
static esp_err_t nfc_read_pages_old(uint8_t start_page, uint8_t page_count, uint8_t *out_buffer, size_t out_size)
{
    if (!initialized || !out_buffer || page_count == 0) return ESP_FAIL;

    size_t offset = 0;
    for (uint8_t page = start_page; page < start_page + page_count; page++) {
        if (offset + 4 > out_size) return ESP_ERR_NO_MEM;
        esp_err_t err = ntag2xx_read_page(&pn532_io, page, out_buffer + offset, 4);
        if (err != ESP_OK) {
            ESP_LOGE(TAG, "Failed to read page %d", page);
            return err;
        }
        offset += 4;
    }
    return ESP_OK;
}
*/

/* --------------------------------------------------------------------------
 * nfc_read_text
 *
 * Lê e descodifica o registo de texto NDEF de uma tag NTAG2xx (páginas 4-11).
 * Preenche out_text com o texto extraído. Retorna true se bem sucedido.
 * -------------------------------------------------------------------------- */
bool nfc_read_text(char *out_text, size_t max_len)
{
    if (!initialized || !out_text) return false;

    /* Lê as páginas 4 a 11 (32 bytes) — suficiente para mensagens NDEF típicas */
    uint8_t raw[32] = {0};
    if (nfc_read_pages(4, 8, raw, sizeof(raw)) != ESP_OK) {
        ESP_LOGE(TAG, "Failed to read pages 4-11");
        return false;
    }

    /* Procura o cabeçalho de registo NDEF de texto (0xD1 seguido do tipo 'T') */
    int record_start = -1;
    for (int i = 0; i < (int)sizeof(raw) - 3; i++) {
        if (raw[i] == 0xD1 && raw[i + 3] == 0x54) {
            record_start = i;
            break;
        }
    }
    if (record_start < 0) {
        ESP_LOGW(TAG, "No NDEF text record found");
        return false;
    }

    /* Parsing do registo (formato short record assumido) */
    uint8_t payload_len = raw[record_start + 2];
    uint8_t status_byte = raw[record_start + 4];
    uint8_t lang_len    = status_byte & 0x3F;
    uint8_t text_start  = record_start + 5 + lang_len;
    uint8_t text_len    = payload_len - 1 - lang_len;

    if (text_start + text_len > sizeof(raw)) {
        ESP_LOGE(TAG, "Text exceeds read buffer");
        return false;
    }
    if (text_len >= max_len) text_len = max_len - 1;

    memcpy(out_text, &raw[text_start], text_len);
    out_text[text_len] = '\0';
    ESP_LOGI(TAG, "NDEF TEXT: %s", out_text);
    return true;
}
