/*
 * system_state.h
 *
 * Interface pública do módulo de estado global do sistema.
 * Agrupa flags de prontidão de cada subsistema e o ID do dispositivo.
 */

#pragma once

#include <stdbool.h>

/* --------------------------------------------------------------------------
 * Funções públicas
 * -------------------------------------------------------------------------- */

/* Reinicializa todas as flags e o device_id */
void system_state_init(void);

/* Sistema completamente inicializado e operacional */
void system_state_set_ready(bool ready);
bool system_state_is_ready(void);

/* Ligação Wi-Fi activa */
void system_state_set_wifi_ready(bool ready);
bool system_state_is_wifi_ready(void);

/* Hora sincronizada via NTP */
void system_state_set_time_ready(bool ready);
bool system_state_is_time_ready(void);

/* Cartão SD montado e acessível */
void system_state_set_sd_ready(bool ready);
bool system_state_is_sd_ready(void);

/* Leitor NFC inicializado */
void system_state_set_nfc_ready(bool ready);
bool system_state_is_nfc_ready(void);

/* Estado do alarme */
void system_state_set_alarm(bool active);
bool system_state_is_alarm(void);

/* Identificador do armário/dispositivo (1-99) */
void system_state_set_device_id(int id);
int  system_state_get_device_id(void);

/* Número de gavetas do armário (1-5) */
void system_state_set_drawer_num(int id);
int  system_state_get_drawer_num(void);


