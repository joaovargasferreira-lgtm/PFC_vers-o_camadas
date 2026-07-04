/*
 * system_state.c
 *
 * Estado global do sistema — flags de prontidão de cada subsistema
 * e identificador do dispositivo (armário).
 * Centraliza a informação de estado para consulta por qualquer módulo
 * sem necessidade de dependências circulares.
 */

#include "system_state.h"
#include <stdio.h>

/* Flags de estado dos subsistemas */
static bool s_system_ready = false;
static bool s_wifi_ready   = false;
static bool s_time_ready   = false;
static bool s_sd_ready     = false;
static bool s_nfc_ready    = false;
static bool s_alarm        = false;

/* Identificador do dispositivo (armário) */
static int s_device_id = CONFIG_DEVICE_ID;

/* Identificador do número de gavetas */
static int s_drawer_num = CONFIG_DEVICE_ID;

/* --------------------------------------------------------------------------
 * system_state_init
 *
 * Inicializa todas as flags a false e o device_id a 0.
 * Deve ser chamado no início de app_main.
 * -------------------------------------------------------------------------- */
void system_state_init(void)
{
    s_system_ready = false;
    s_wifi_ready   = false;
    s_time_ready   = false;
    s_sd_ready     = false;
    s_nfc_ready    = false;
    s_alarm        = false;
    s_device_id    = 0;
    s_drawer_num    = 5;
}

/* Funções de acesso ao flag s_system_ready */
void system_state_set_ready(bool ready)   { s_system_ready = ready; }
bool system_state_is_ready(void)          { return s_system_ready; }

/* Funções de acesso ao flag s_wifi_ready */
void system_state_set_wifi_ready(bool ready) { s_wifi_ready = ready; }
bool system_state_is_wifi_ready(void)        { return s_wifi_ready; }

/* Funções de acesso ao flag s_time_ready */
void system_state_set_time_ready(bool ready) { s_time_ready = ready; }
bool system_state_is_time_ready(void)        { return s_time_ready; }

/* Funções de acesso ao flag s_sd_ready */
void system_state_set_sd_ready(bool ready) { s_sd_ready = ready; }
bool system_state_is_sd_ready(void)        { return s_sd_ready; }

/* Funções de acesso ao flag s_nfc_ready */
void system_state_set_nfc_ready(bool ready) { s_nfc_ready = ready; }
bool system_state_is_nfc_ready(void)        { return s_nfc_ready; }

/* Funções de acesso ao flag s_alarm */
void system_state_set_alarm(bool active) { s_alarm = active; }
bool system_state_is_alarm(void)         { return s_alarm; }

/* Funções de acesso ao device_id */
void system_state_set_device_id(int id) { s_device_id = id; }
int  system_state_get_device_id(void)   { return s_device_id; }

/* Funções de acesso ao drawer_num */
void system_state_set_drawer_num(int id) { s_drawer_num = id; }
int  system_state_get_drawer_num(void)   { return s_drawer_num; }
