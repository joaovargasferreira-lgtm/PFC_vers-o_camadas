/*
 * sdcard.h
 *
 * Interface pública do módulo de gestão do cartão SD.
 */

#pragma once

#include "esp_err.h"

/* Ponto de montagem do sistema de ficheiros FAT no SD */
#define MOUNT_POINT "/sdcard"

/* --------------------------------------------------------------------------
 * Funções públicas
 * -------------------------------------------------------------------------- */

/* Monta o cartão SD via SDSPI e verifica o acesso com ficheiro de teste */
esp_err_t sdcard_mount(void);

/* Desmonta o sistema de ficheiros e liberta o barramento SPI */
void sdcard_unmount(void);
