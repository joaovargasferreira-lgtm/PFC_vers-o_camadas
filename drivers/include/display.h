/*
 * display.h
 *
 * Interface pública do módulo de ecrã.
 * Gere o LCD ILI9341 com touch XPT2046 via LVGL v8.
 * Inclui todos os ecrãs de interacção com o utilizador.
 */

#pragma once

#include "esp_err.h"
#include "esp_wifi.h"
#include <stdbool.h>
#include <stdint.h>
#include <stddef.h>

/* --------------------------------------------------------------------------
 * Funções públicas
 * -------------------------------------------------------------------------- */

/* Inicializa o barramento SPI, SD, LCD, touch e LVGL */
esp_err_t display_init(void);

/* Processa os timers e eventos pendentes do LVGL (chamar periodicamente) */
void display_process(void);

/* Retorna true se o ecrã foi inicializado */
bool display_ready(void);

/* Actualiza o texto da barra de estado */
void display_set_status(const char *msg);

/* Actualiza a flag NTP para apresentar as horas */
void refresh_standby_ntp(void);

/* Apresenta a lista de redes Wi-Fi e aguarda selecção; retorna true se seleccionado */
bool display_select_wifi(wifi_ap_record_t *aps, uint16_t count, char *ssid, size_t ssid_len, uint32_t timeout_ms);

/* Apresenta o teclado QWERTY para introdução de password; retorna sempre true */
bool display_enter_password(char *password, size_t password_len);

/* Apresenta teclado numérico para ID do armário (1-99); retorna true se confirmado */
bool display_enter_device_id(int *device_id, uint32_t timeout_ms);

/* Apresenta botões de selecção do número de gavetas (1-5); retorna true se seleccionado */
bool display_select_doors(int *doors, uint32_t timeout_ms);

/* Apresenta botões de selecção de gaveta (1 a max_drawers); retorna true se seleccionado */
bool display_select_drawer(int max_drawers, int *drawer_id, uint32_t timeout_ms);

