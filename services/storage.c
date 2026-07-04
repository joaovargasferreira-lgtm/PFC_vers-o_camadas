/*
 * storage.c
 *
 * Persistência de configurações no cartão SD.
 * Gere três ficheiros de configuração:
 *   - wifi.cfg  : SSID e password da rede Wi-Fi (formato: ssid;password)
 *   - door.cfg  : número de gavetas activas (inteiro 1-5)
 *   - id.cfg    : ID do armário/dispositivo (inteiro 1-99)
 */

#include "storage.h"
#include <stdio.h>
#include <string.h>
#include "esp_log.h"

/* Caminhos dos ficheiros de configuração no SD */
#define WIFI_CFG "/sdcard/wifi.cfg"
#define DOOR_CFG "/sdcard/door.cfg"
#define ID_CFG   "/sdcard/id.cfg"

static const char *TAG = "STORAGE";

/* --------------------------------------------------------------------------
 * storage_save_wifi
 *
 * Guarda o SSID e password no ficheiro wifi.cfg (formato: ssid;password).
 * Retorna true se a escrita foi bem sucedida.
 * -------------------------------------------------------------------------- */
bool storage_save_wifi(const char *ssid, const char *password)
{
    FILE *f = fopen(WIFI_CFG, "w");
    if (f == NULL) {
        ESP_LOGE(TAG, "Cannot create wifi.cfg");
        return false;
    }
    fprintf(f, "%s;%s\n", ssid, password);
    fclose(f);
    ESP_LOGI(TAG, "wifi.cfg saved");
    return true;
}

/* --------------------------------------------------------------------------
 * storage_load_wifi
 *
 * Lê o SSID e password do ficheiro wifi.cfg.
 * Retorna true se os valores foram lidos com sucesso.
 * -------------------------------------------------------------------------- */
bool storage_load_wifi(char *ssid, size_t ssid_len, char *password, size_t password_len)
{
    FILE *f = fopen(WIFI_CFG, "r");
    if (f == NULL) {
        ESP_LOGW(TAG, "wifi.cfg not found");
        return false;
    }

    char line[256];
    if (fgets(line, sizeof(line), f) == NULL) {
        fclose(f);
        return false;
    }
    fclose(f);

    /* Separa o SSID da password pelo delimitador ';' */
    char *sep = strchr(line, ';');
    if (sep == NULL) {
        ESP_LOGE(TAG, "Invalid wifi.cfg");
        return false;
    }
    *sep = 0;

    strncpy(ssid, line, ssid_len - 1);
    ssid[ssid_len - 1] = 0;

    strncpy(password, sep + 1, password_len - 1);
    password[password_len - 1] = 0;
    password[strcspn(password, "\r\n")] = 0;

    ESP_LOGI(TAG, "wifi.cfg loaded");
    return true;
}

/* --------------------------------------------------------------------------
 * storage_save_doors
 *
 * Guarda o número de gavetas no ficheiro door.cfg.
 * Retorna true se a escrita foi bem sucedida.
 * -------------------------------------------------------------------------- */
bool storage_save_doors(int doors)
{
    FILE *f = fopen(DOOR_CFG, "w");
    if (f == NULL) {
        ESP_LOGE(TAG, "Cannot create door.cfg");
        return false;
    }
    fprintf(f, "%d\n", doors);
    fclose(f);
    ESP_LOGI(TAG, "door.cfg saved");
    return true;
}

/* --------------------------------------------------------------------------
 * storage_load_doors
 *
 * Lê o número de gavetas do ficheiro door.cfg.
 * Valida o intervalo (1-5). Retorna true se o valor é válido.
 * -------------------------------------------------------------------------- */
bool storage_load_doors(int *doors)
{
    FILE *f = fopen(DOOR_CFG, "r");
    if (f == NULL) {
        ESP_LOGW(TAG, "door.cfg not found");
        return false;
    }

    int value;
    if (fscanf(f, "%d", &value) != 1) {
        fclose(f);
        ESP_LOGE(TAG, "Invalid door.cfg");
        return false;
    }
    fclose(f);

    if (value < 1 || value > 5) {
        ESP_LOGE(TAG, "Invalid door count");
        return false;
    }

    *doors = value;
    ESP_LOGI(TAG, "door.cfg loaded (%d)", value);
    return true;
}

/* --------------------------------------------------------------------------
 * storage_has_wifi_config
 *
 * Verifica se o ficheiro wifi.cfg existe no SD.
 * Retorna true se o ficheiro for acessível.
 * -------------------------------------------------------------------------- */
bool storage_has_wifi_config(void)
{
    FILE *f = fopen(WIFI_CFG, "r");
    if (f == NULL) return false;
    fclose(f);
    return true;
}

/* --------------------------------------------------------------------------
 * storage_save_device_id
 *
 * Guarda o ID do dispositivo no ficheiro id.cfg.
 * Retorna true se a escrita foi bem sucedida.
 * -------------------------------------------------------------------------- */
bool storage_save_device_id(int device_id)
{
    FILE *f = fopen(ID_CFG, "w");
    if (f == NULL) {
        ESP_LOGE(TAG, "Cannot create id.cfg");
        return false;
    }
    fprintf(f, "%d\n", device_id);
    fclose(f);
    ESP_LOGI(TAG, "id.cfg saved (%d)", device_id);
    return true;
}

/* --------------------------------------------------------------------------
 * storage_load_device_id
 *
 * Lê o ID do dispositivo do ficheiro id.cfg.
 * Valida o intervalo (1-99). Retorna true se o valor é válido.
 * -------------------------------------------------------------------------- */
bool storage_load_device_id(int *device_id)
{
    FILE *f = fopen(ID_CFG, "r");
    if (f == NULL) {
        ESP_LOGW(TAG, "id.cfg not found");
        return false;
    }

    int value;
    if (fscanf(f, "%d", &value) != 1) {
        fclose(f);
        ESP_LOGE(TAG, "Invalid id.cfg");
        return false;
    }
    fclose(f);

    if (value < 1 || value > 99) {
        ESP_LOGE(TAG, "Device ID %d out of range (1-99)", value);
        return false;
    }

    *device_id = value;
    ESP_LOGI(TAG, "id.cfg loaded (%d)", value);
    return true;
}
