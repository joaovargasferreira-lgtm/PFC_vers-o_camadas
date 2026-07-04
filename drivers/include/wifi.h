/*
 * wifi.h
 *
 * Interface pública do módulo de gestão Wi-Fi.
 * Inclui ligação STA, reconexão automática, sincronização NTP e scan de redes.
 */

#pragma once

#include "esp_err.h"
#include "esp_wifi.h"
#include "freertos/FreeRTOS.h"
#include <stdbool.h>
#include <stddef.h>

/* --------------------------------------------------------------------------
 * Funções públicas
 * -------------------------------------------------------------------------- */

/* Define as credenciais Wi-Fi em memória (SSID e password) */
esp_err_t wifi_set_credentials(const char *ssid, const char *password);

/* Inicializa o Wi-Fi em modo STA e aguarda ligação (até 15 s) */
esp_err_t wifi_init_sta(void);

/* Sincroniza a hora via NTP com até 3 tentativas; retorna true se bem sucedido */
bool wifi_sync_time(void);

/* Versão anterior da sincronização NTP — tentativa única */
bool wifi_sync_time_old(void);

/* Preenche buffer com a data/hora actual (formato "YYYY-MM-DD HH:MM:SS") */
void wifi_get_current_datetime(char *buffer, size_t len);

/* Retorna true se a ligação Wi-Fi estiver activa */
bool wifi_is_connected(void);

/* Força uma tentativa imediata de reconexão */
void wifi_force_reconnect(void);

/* Faz scan de redes disponíveis e preenche o array aps */
esp_err_t wifi_scan_networks(wifi_ap_record_t *aps, uint16_t *count, TickType_t timeout_ticks);

/* Desliga o Wi-Fi e limpa o estado (usado antes de reconfigurar) */
void wifi_reset(void);

/* Suspende a tarefa de reconexão automática */
void wifi_pause_reconnect(void);

/* Retoma a tarefa de reconexão automática */
void wifi_resume_reconnect(void);
