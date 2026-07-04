/*
 * storage.h
 *
 * Interface pública do módulo de persistência de configurações no SD.
 * Gere os ficheiros wifi.cfg, door.cfg e id.cfg.
 */

#pragma once

#include <stdbool.h>
#include <stddef.h>


/* --------------------------------------------------------------------------
 * Funções públicas
 * -------------------------------------------------------------------------- */

/* Guarda as credenciais Wi-Fi no SD */
bool storage_save_wifi(const char *ssid, const char *password);

/* Lê as credenciais Wi-Fi do SD */
bool storage_load_wifi(char *ssid, size_t ssid_len, char *password, size_t password_len);

/* Guarda o número de gavetas no SD */
bool storage_save_doors(int doors);

/* Lê o número de gavetas do SD */
bool storage_load_doors(int *doors);

/* Verifica se o ficheiro de configuração Wi-Fi existe */
bool storage_has_wifi_config(void);

/* Guarda o ID do dispositivo no SD */
bool storage_save_device_id(int device_id);

/* Lê o ID do dispositivo do SD */
bool storage_load_device_id(int *device_id);
