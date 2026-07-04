/*
 * sdcard.c
 *
 * Montagem e desmontagem do cartão SD via SPI (modo SDSPI do ESP-IDF).
 * Monta o sistema de ficheiros FAT em /sdcard e verifica o acesso
 * com um ficheiro de teste na primeira montagem.
 *
 * Nota: o barramento SPI é inicializado em display.c (barramento partilhado).
 * Este módulo usa o slot SPI2_HOST já inicializado.
 */

#include "sdcard.h"
#include "esp_log.h"
#include "esp_vfs_fat.h"
#include "sdmmc_cmd.h"
#include "driver/sdspi_host.h"
#include "driver/spi_common.h"

static const char *TAG = "SDCARD";

/* Handle do cartão SD — NULL se não estiver montado */
static sdmmc_card_t *s_card = NULL;

/* Pinos de ligação do SD ao barramento SPI */
#define PIN_CS   5
#define PIN_SCLK 18
#define PIN_MOSI 23
#define PIN_MISO 19

/* --------------------------------------------------------------------------
 * sdcard_mount
 *
 * Monta o cartão SD em /sdcard via SDSPI.
 * Imprime as informações do cartão e verifica o acesso com um ficheiro de teste.
 * Retorna ESP_OK se a montagem foi bem sucedida.
 * -------------------------------------------------------------------------- */
esp_err_t sdcard_mount(void)
{
    ESP_LOGI(TAG, "Inicializando SD card no modo SPI...");

    /* Configuração do dispositivo SD no slot SPI2 */
    sdspi_device_config_t slot_config = SDSPI_DEVICE_CONFIG_DEFAULT();
    slot_config.gpio_cs = PIN_CS;
    slot_config.host_id = SPI2_HOST;

    /* Configuração do host SPI */
    sdmmc_host_t host = SDSPI_HOST_DEFAULT();
    host.max_freq_khz = SDMMC_FREQ_DEFAULT;   /* 20 MHz */

    /* Opções de montagem do sistema de ficheiros FAT */
    esp_vfs_fat_sdmmc_mount_config_t mount_config = {
        .format_if_mount_failed = false,
        .max_files              = 5,
        .allocation_unit_size   = 16 * 1024,
    };

    /* Montagem do cartão */
    esp_err_t ret = esp_vfs_fat_sdspi_mount(MOUNT_POINT, &host, &slot_config, &mount_config, &s_card);
    if (ret != ESP_OK) {
        ESP_LOGE(TAG, "Falha ao montar SD card: %s", esp_err_to_name(ret));
        return ret;
    }

    sdmmc_card_print_info(stdout, s_card);
    ESP_LOGI(TAG, "SD card montado em '%s'", MOUNT_POINT);

    /* Ficheiro de teste para verificar a escrita no SD */
    const char *test_file = MOUNT_POINT "/teste_sd.txt";
    FILE *f = fopen(test_file, "w");
    if (f == NULL) {
        ESP_LOGE(TAG, "Falha ao criar ficheiro de teste");
        return ESP_FAIL;
    }
    fprintf(f, "Teste do SD card - ESP32 funcionando.\n");
    fclose(f);
    ESP_LOGI(TAG, "Ficheiro de teste escrito: %s", test_file);

    return ESP_OK;
}

/* --------------------------------------------------------------------------
 * sdcard_unmount
 *
 * Desmonta o sistema de ficheiros e liberta o barramento SPI.
 * -------------------------------------------------------------------------- */
void sdcard_unmount(void)
{
    if (s_card != NULL) {
        esp_vfs_fat_sdcard_unmount(MOUNT_POINT, s_card);
        ESP_LOGI(TAG, "SD card desmontado");
        s_card = NULL;
    }
    spi_bus_free(SPI2_HOST);
}
