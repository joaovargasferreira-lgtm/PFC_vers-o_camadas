/*
 * display.c
 *
 * Gestão do ecrã LCD ILI9341 (240×320) com touch XPT2046 via SPI partilhado.
 * Usa a biblioteca LVGL v8 para renderização da interface gráfica.
 * Inclui também a montagem do cartão SD no mesmo barramento SPI.
 *
 * Ecrãs disponíveis:
 *   - Standby       : ID do armário e identificação da instalação
 *   - Selecção WiFi : lista de redes detectadas pelo scan
 *   - Password      : teclado QWERTY para introdução da password
 *   - ID Armário    : teclado numérico para introdução do ID (1-99)
 *   - Nº Gavetas    : botões 1-5 para selecção do número de gavetas
 *   - Selecção Gaveta: botões 1-N para o utilizador escolher a gaveta
 */

#include "display.h"
#include "esp_wifi.h"
#include <string.h>
#include <stdlib.h>
#include <assert.h>
#include "freertos/FreeRTOS.h"
#include "freertos/task.h"
#include "system_state.h"
#include "esp_log.h"
#include "esp_timer.h"
#include "driver/gpio.h"
#include "driver/spi_master.h"
#include "esp_lcd_panel_io.h"
#include "esp_lcd_panel_ops.h"
#include "esp_lcd_panel_vendor.h"
#include "esp_lcd_ili9341.h"
#include "esp_vfs_fat.h"
#include "sdmmc_cmd.h"
#include "driver/sdspi_host.h"
#include "lvgl.h"
#include "time.h"

static const char *TAG = "DISPLAY";

/* --------------------------------------------------------------------------
 * Definições de hardware — pinos SPI partilhado (LCD + Touch + SD)
 * -------------------------------------------------------------------------- */
#define SHARED_SPI_HOST   SPI2_HOST
#define PIN_NUM_MOSI      23
#define PIN_NUM_MISO      19
#define PIN_NUM_SCLK      18
#define PIN_NUM_LCD_CS    21
#define PIN_NUM_TOUCH_CS  22
#define PIN_SD_CS          5
#define PIN_NUM_LCD_DC     2
#define PIN_NUM_LCD_RST    4
#define PIN_NUM_TOUCH_IRQ 27

/* Resolução do LCD ILI9341 */
#define LCD_H_RES  240
#define LCD_V_RES  320

/* Limites de calibração do touch XPT2046 (valores raw ADC) */
#define TOUCH_MIN_X  300
#define TOUCH_MAX_X 3900
#define TOUCH_MIN_Y  200
#define TOUCH_MAX_Y 3800

/* --------------------------------------------------------------------------
 * Layout do ecrã
 *
 *   y=0    ┌──────────────────────┐
 *          │   STATUS BAR (36px)  │  ← s_status_bar, criado uma vez
 *   y=36   ├──────────────────────┤
 *          │                      │
 *          │   ÁREA DE CONTEÚDO   │  ← widgets criados/destruídos aqui
 *          │                      │
 *   y=320  └──────────────────────┘
 *
 * Nota: lv_keyboard e lv_btnmatrix são criados como filhos de lv_scr_act()
 * (não de um container) porque o LVGL v8 os posiciona relativamente ao ecrã.
 * Guardamos ponteiros estáticos para cada widget activo e chamamos lv_obj_del()
 * explicitamente em show_standby_content().
 * -------------------------------------------------------------------------- */
#define STATUS_H   36
#define CONTENT_Y  STATUS_H
#define CONTENT_H  (LCD_V_RES - STATUS_H)

/* --------------------------------------------------------------------------
 * Estado do módulo
 * -------------------------------------------------------------------------- */
static bool                   s_display_ready  = false;
static sdmmc_card_t          *s_card           = NULL;
static lv_disp_drv_t          disp_drv;
static lv_indev_drv_t         indev_drv;
static spi_device_handle_t    touch_spi_handle = NULL;
static esp_lcd_panel_handle_t panel_handle     = NULL;

/* Barra de estado — criada uma vez, nunca destruída */
static lv_obj_t *s_status_bar   = NULL;
static lv_obj_t *s_status_label = NULL;

/* Labels do ecrã de standby — recriadas por show_standby_content() */
static lv_obj_t *s_standby_lbl1 = NULL; /* Cabinet-xx */
static lv_obj_t *s_standby_lbl2 = NULL; /* P.39-ISEL */
static lv_obj_t *s_standby_lbl3 = NULL; /* date */
static lv_obj_t *s_standby_lbl4 = NULL; /* time */

/* Widgets do ecrã activo — limpos ao voltar ao standby */
static lv_obj_t *s_active_title   = NULL;
static lv_obj_t *s_active_widget1 = NULL;   /* lista / textarea / btnmatrix */
static lv_obj_t *s_active_widget2 = NULL;   /* teclado (ecrã de password) */

/* Valor numérico introduzido pelo utilizador (ID do armário) */
static int s_entered_device_id = 0;

/* Flag que identifica se a data/hora já está atualizado pelo NTP, e se pode exibir */
bool ntp_sincronizado = false;

/* Flag partilhada de conclusão de interacção */
static volatile bool s_ui_finished = false;

/* Buffers de resultado das interacções */
static char s_selected_ssid[33]    = {0};
static char s_entered_password[65] = {0};
static int  s_selected_doors       = 0;
static int  s_selected_drawer      = 0;

/* Aliases para os widgets do ecrã Wi-Fi */
static lv_obj_t *s_wifi_list_obj = NULL;
static lv_obj_t *s_wifi_ta       = NULL;

/* Mapa de botões para o selector de gavetas — lifetime estático exigido pelo LVGL */
static const char *s_drawer_map[12];
static char        s_drawer_labels[5][4];

/* --------------------------------------------------------------------------
 * safe_del
 *
 * Elimina um widget LVGL e limpa o ponteiro.
 * -------------------------------------------------------------------------- */
static void safe_del(lv_obj_t **obj)
{
    if (obj && *obj) {
        lv_obj_del(*obj);
        *obj = NULL;
    }
}

/* --------------------------------------------------------------------------
 * delete_active_screen
 *
 * Elimina explicitamente todos os widgets do ecrã interactivo activo.
 * Necessário para remover lv_keyboard e lv_btnmatrix de forma fiável no LVGL v8.
 * -------------------------------------------------------------------------- */
static void delete_active_screen(void)
{
    safe_del(&s_active_widget2);   /* teclado primeiro (referencia widget1) */
    safe_del(&s_active_widget1);
    safe_del(&s_active_title);
    s_wifi_list_obj = NULL;
    s_wifi_ta       = NULL;
}



static void standby_clock_timer_cb(lv_timer_t *timer)
{
    // Only update if the standby time label actually exists on screen
    if (s_standby_lbl1 != NULL && s_standby_lbl3 != NULL && s_standby_lbl4 != NULL) 
    {
        
        lv_label_set_text_fmt(s_standby_lbl1, "Cabinet-%d", system_state_get_device_id());

        time_t now;
        struct tm timeinfo;
        time(&now);
        localtime_r(&now, &timeinfo);

        // Update Time (Label 4) -> HH:MM:SS
        lv_label_set_text_fmt(s_standby_lbl4, "%02d:%02d:%02d", 
                              timeinfo.tm_hour, timeinfo.tm_min, timeinfo.tm_sec);

        // Update Date (Label 3) -> DD/MM/YYYY
        lv_label_set_text_fmt(s_standby_lbl3, "%02d/%02d/%04d", 
                              timeinfo.tm_mday, timeinfo.tm_mon + 1, timeinfo.tm_year + 1900);
    }
}

/* --------------------------------------------------------------------------
 * show_standby_content
 *
 * Remove o ecrã interactivo activo e apresenta as duas linhas de standby.
 * -------------------------------------------------------------------------- */
static void show_standby_content(void)
{
    /* Remove o ecrã interactivo activo */
    delete_active_screen();

    /* Remove as labels de standby anteriores (em chamadas repetidas) */
    safe_del(&s_standby_lbl1);
    safe_del(&s_standby_lbl2);

    /* Cria as duas linhas de mensagem de standby abaixo da barra de estado */
    lv_obj_t *scr = lv_scr_act();

    s_standby_lbl1 = lv_label_create(scr);
    lv_obj_set_style_text_color(s_standby_lbl1, lv_color_hex(0xffffff), LV_PART_MAIN);
    lv_obj_set_style_text_font(s_standby_lbl1, &lv_font_montserrat_28, LV_PART_MAIN);
    lv_obj_align(s_standby_lbl1, LV_ALIGN_CENTER, 0, -14);

    s_standby_lbl2 = lv_label_create(scr);
    lv_label_set_text(s_standby_lbl2, "P.39-ISEL");
    lv_obj_set_style_text_color(s_standby_lbl2, lv_color_hex(0xffffff), LV_PART_MAIN);
    lv_obj_set_style_text_font(s_standby_lbl2, &lv_font_montserrat_28, LV_PART_MAIN);
    lv_obj_align(s_standby_lbl2, LV_ALIGN_CENTER, 0, 14);

     /* Criação da Label 3 (Data) */
    s_standby_lbl3 = lv_label_create(scr);
    lv_obj_set_style_text_color(s_standby_lbl3, lv_color_hex(0xffffff), LV_PART_MAIN);
    lv_obj_set_style_text_font(s_standby_lbl3, &lv_font_montserrat_16, LV_PART_MAIN);
    lv_obj_align(s_standby_lbl3, LV_ALIGN_CENTER, 0, 42);

    /* Criação da Label 4 (Hora) */
    s_standby_lbl4 = lv_label_create(scr);
    lv_obj_set_style_text_color(s_standby_lbl4, lv_color_hex(0xffffff), LV_PART_MAIN);
    lv_obj_set_style_text_font(s_standby_lbl4, &lv_font_montserrat_16, LV_PART_MAIN);
    lv_obj_align(s_standby_lbl4, LV_ALIGN_CENTER, 0, 62);

    // 2. DECISÃO DE FLUXO: O que colocar nas labels?
    if (!ntp_sincronizado)
    {
        // Fase de Setup: Linhas de data/hora ficam vazias
        lv_label_set_text(s_standby_lbl1, "");
        lv_label_set_text(s_standby_lbl3, "");
        lv_label_set_text(s_standby_lbl4, "");
    }
    else
    {
        // A voltar do NFC (Setup já acabou): Repõe o texto fixo e a data imediatamente
        lv_label_set_text_fmt(s_standby_lbl1, "Cabinet-%d", system_state_get_device_id());

        // Atualiza a data atual
        time_t now;
        struct tm t;
        time(&now);
        localtime_r(&now, &t);

        lv_label_set_text_fmt(s_standby_lbl3, "%02d/%02d/%04d", t.tm_mday, t.tm_mon + 1, t.tm_year + 1900);
        lv_label_set_text_fmt(s_standby_lbl4, "%02d:%02d:%02d", t.tm_hour, t.tm_min, t.tm_sec);
    }
     

    /* Força redesenho imediato */
    lv_refr_now(NULL);
}

/* --------------------------------------------------------------------------
 * refresh_standby_ntp
 *
 * Actualiza o estado da flag NTP, para indicar que o sistema já obeteve a data 
 * correta, e que o LCD já pode apresentar a data e as horas.
 * -------------------------------------------------------------------------- */
void refresh_standby_ntp(void)
{
    ntp_sincronizado = true;
}

/* --------------------------------------------------------------------------
 * hide_standby
 *
 * Remove as labels de standby antes de apresentar um ecrã interactivo.
 * -------------------------------------------------------------------------- */
static void hide_standby(void)
{
    safe_del(&s_standby_lbl1);
    safe_del(&s_standby_lbl2);
    safe_del(&s_standby_lbl3); // Added
    safe_del(&s_standby_lbl4); // Added
}

/* --------------------------------------------------------------------------
 * display_set_status
 *
 * Actualiza o texto da barra de estado. Ignora actualizações com o mesmo texto.
 * Força redesenho imediato apenas do label alterado.
 * -------------------------------------------------------------------------- */
void display_set_status(const char *msg)
{
    if (!msg || !s_status_label) return;

    const char *current = lv_label_get_text(s_status_label);
    if (current && strcmp(current, msg) == 0) return;

    ESP_LOGI("STATUS", "SET STATUS: %s", msg);
    lv_label_set_text(s_status_label, msg);

    /* Força o redesenho imediato apenas do label */
    lv_obj_invalidate(s_status_label);
    lv_refr_now(NULL);
}

/* --------------------------------------------------------------------------
 * Ecrã de selecção de rede Wi-Fi
 * -------------------------------------------------------------------------- */

/* Callback de selecção de item na lista Wi-Fi */
static void wifi_list_event_cb(lv_event_t *e)
{
    lv_obj_t   *btn = lv_event_get_target(e);
    const char *txt = lv_list_get_btn_text(s_wifi_list_obj, btn);
    if (!txt) return;
    strncpy(s_selected_ssid, txt, sizeof(s_selected_ssid) - 1);
    s_selected_ssid[sizeof(s_selected_ssid) - 1] = '\0';
    s_ui_finished = true;
}

/* Apresenta a lista de redes Wi-Fi e aguarda selecção ou timeout.
 * Preenche ssid com a rede seleccionada. Retorna true se seleccionada. */
bool display_select_wifi(wifi_ap_record_t *aps, uint16_t count, char *ssid, size_t ssid_len, uint32_t timeout_ms)
{
    s_ui_finished      = false;
    s_selected_ssid[0] = '\0';

    hide_standby();
    lv_obj_t *scr = lv_scr_act();

    s_active_title = lv_label_create(scr);
    lv_label_set_text(s_active_title, "Select WiFi");
    lv_obj_set_style_text_color(s_active_title, lv_color_hex(0xffffff), LV_PART_MAIN);
    lv_obj_set_pos(s_active_title, 4, CONTENT_Y + 4);

    s_wifi_list_obj = lv_list_create(scr);
    lv_obj_set_size(s_wifi_list_obj, LCD_H_RES, CONTENT_H - 28);
    lv_obj_set_pos(s_wifi_list_obj, 0, CONTENT_Y + 28);
    s_active_widget1 = s_wifi_list_obj;

    for (int i = 0; i < count; i++) {
        lv_obj_t *btn = lv_list_add_btn(s_wifi_list_obj, LV_SYMBOL_WIFI, (char *)aps[i].ssid);
        lv_obj_add_event_cb(btn, wifi_list_event_cb, LV_EVENT_CLICKED, NULL);
    }

    uint64_t start = esp_timer_get_time() / 1000;
    while (!s_ui_finished) {
        display_process();
        if ((esp_timer_get_time() / 1000) - start > timeout_ms) {
            show_standby_content();
            return false;
        }
        vTaskDelay(pdMS_TO_TICKS(10));
    }

    strncpy(ssid, s_selected_ssid, ssid_len);
    show_standby_content();
    return true;
}

/* --------------------------------------------------------------------------
 * Ecrã de introdução de password Wi-Fi
 * -------------------------------------------------------------------------- */

/* Callback do teclado — confirma quando o utilizador prime OK (LV_EVENT_READY) */
static void password_keyboard_cb(lv_event_t *e)
{
    if (lv_event_get_code(e) == LV_EVENT_READY) {
        strncpy(s_entered_password, lv_textarea_get_text(s_wifi_ta), sizeof(s_entered_password));
        s_ui_finished = true;
    }
}

/* Apresenta o teclado QWERTY para introdução da password.
 * Bloqueia até o utilizador confirmar. Retorna sempre true. */
bool display_enter_password(char *password, size_t password_len)
{
    s_ui_finished         = false;
    s_entered_password[0] = '\0';

    hide_standby();
    lv_obj_t *scr = lv_scr_act();

    s_active_title = lv_label_create(scr);
    lv_label_set_text(s_active_title, "WiFi Password");
    lv_obj_set_style_text_color(s_active_title, lv_color_hex(0xffffff), LV_PART_MAIN);
    lv_obj_set_pos(s_active_title, 4, CONTENT_Y + 4);

    /* Textarea para visualização da password */
    s_wifi_ta = lv_textarea_create(scr);
    lv_obj_set_size(s_wifi_ta, LCD_H_RES - 8, 34);
    lv_obj_set_pos(s_wifi_ta, 4, CONTENT_Y + 26);
    lv_textarea_set_password_mode(s_wifi_ta, false);
    lv_textarea_set_one_line(s_wifi_ta, true);
    s_active_widget1 = s_wifi_ta;

    /* Teclado QWERTY — criado depois da textarea para que a referência seja válida */
    lv_obj_t *kb = lv_keyboard_create(scr);
    lv_keyboard_set_textarea(kb, s_wifi_ta);
    lv_obj_set_width(kb, LCD_H_RES);
    lv_obj_align(kb, LV_ALIGN_BOTTOM_MID, 0, 0);
    lv_obj_set_style_bg_color(kb, lv_color_hex(0xffffff), LV_PART_ITEMS);
    lv_obj_set_style_text_color(kb, lv_color_hex(0x000000), LV_PART_ITEMS);
    lv_obj_set_style_bg_color(kb, lv_color_hex(0xffffff), LV_PART_ITEMS | LV_STATE_CHECKED);
    lv_obj_set_style_bg_color(kb, lv_color_hex(0xffffff), LV_PART_ITEMS | LV_STATE_PRESSED);
    lv_obj_add_event_cb(kb, password_keyboard_cb, LV_EVENT_ALL, NULL);
    s_active_widget2 = kb;

    while (!s_ui_finished) {
        display_process();
        vTaskDelay(pdMS_TO_TICKS(10));
    }

    strncpy(password, s_entered_password, password_len);
    show_standby_content();
    return true;
}

/* --------------------------------------------------------------------------
 * Ecrã de introdução do ID do armário (1-99)
 *
 * Teclado numérico; o utilizador tem de introduzir um valor válido (1-99)
 * e confirmar com OK. Se o valor for inválido, o campo é limpo para nova
 * tentativa. Um timeout devolve false para o chamador usar o valor do SD.
 * -------------------------------------------------------------------------- */

/* Callback do teclado numérico — valida e aceita o ID introduzido */
static void device_id_keyboard_cb(lv_event_t *e)
{
    lv_event_code_t code = lv_event_get_code(e);
    if (code == LV_EVENT_READY) {
        lv_obj_t   *ta  = lv_keyboard_get_textarea((lv_obj_t *)lv_event_get_target(e));
        const char *txt = lv_textarea_get_text(ta);
        int         val = (txt && txt[0]) ? atoi(txt) : 0;

        if (val >= 1 && val <= 99) {
            s_entered_device_id = val;
            s_ui_finished       = true;
        } else {
            /* Fora do intervalo — limpa o campo para nova tentativa */
            lv_textarea_set_text(ta, "");
        }
    }
    /* LV_EVENT_CANCEL (tecla ×) é ignorado intencionalmente */
}

/* Apresenta o teclado numérico para introdução do ID do armário.
 * Retorna true se um ID válido foi confirmado dentro do timeout. */
bool display_enter_device_id(int *device_id, uint32_t timeout_ms)
{
    s_ui_finished       = false;
    s_entered_device_id = 0;

    hide_standby();
    lv_obj_t *scr = lv_scr_act();

    s_active_title = lv_label_create(scr);
    lv_label_set_text(s_active_title, "Cabinet ID (1-99)");
    lv_obj_set_style_text_color(s_active_title, lv_color_hex(0xffffff), LV_PART_MAIN);
    lv_obj_set_pos(s_active_title, 4, CONTENT_Y + 4);

    /* Textarea de entrada — apenas dígitos, máximo 2 caracteres */
    lv_obj_t *ta = lv_textarea_create(scr);
    lv_obj_set_size(ta, LCD_H_RES - 8, 40);
    lv_obj_set_pos(ta, 4, CONTENT_Y + 30);
    lv_textarea_set_one_line(ta, true);
    lv_textarea_set_max_length(ta, 2);
    lv_textarea_set_accepted_chars(ta, "0123456789");
    lv_obj_set_style_text_font(ta, &lv_font_montserrat_28, LV_PART_MAIN);
    s_active_widget1 = ta;

    /* Teclado numérico */
    lv_obj_t *kb = lv_keyboard_create(scr);
    lv_keyboard_set_mode(kb, LV_KEYBOARD_MODE_NUMBER);
    lv_keyboard_set_textarea(kb, ta);
    lv_obj_set_width(kb, LCD_H_RES);
    lv_obj_align(kb, LV_ALIGN_BOTTOM_MID, 0, 0);
    lv_obj_set_style_bg_color(kb, lv_color_hex(0xffffff), LV_PART_ITEMS);
    lv_obj_set_style_text_color(kb, lv_color_hex(0x000000), LV_PART_ITEMS);
    lv_obj_set_style_bg_color(kb, lv_color_hex(0xffffff), LV_PART_ITEMS | LV_STATE_CHECKED);
    lv_obj_set_style_bg_color(kb, lv_color_hex(0xffffff), LV_PART_ITEMS | LV_STATE_PRESSED);
    lv_obj_add_event_cb(kb, device_id_keyboard_cb, LV_EVENT_ALL, NULL);
    s_active_widget2 = kb;

    uint64_t start = esp_timer_get_time() / 1000;
    while (!s_ui_finished) {
        display_process();
        if ((esp_timer_get_time() / 1000) - start > timeout_ms) {
            show_standby_content();
            return false;
        }
        vTaskDelay(pdMS_TO_TICKS(10));
    }

    *device_id = s_entered_device_id;
    show_standby_content();
    return true;
}

/* --------------------------------------------------------------------------
 * Ecrã de selecção do número de gavetas (setup)
 * -------------------------------------------------------------------------- */

/* Callback dos botões de selecção de número de gavetas */
static void door_btn_cb(lv_event_t *e)
{
    lv_obj_t *btn = lv_event_get_target(e);
    uint16_t  id  = lv_btnmatrix_get_selected_btn(btn);
    if (id == LV_BTNMATRIX_BTN_NONE) return;
    s_selected_doors = atoi(lv_btnmatrix_get_btn_text(btn, id));
    s_ui_finished    = true;
}

/* Apresenta botões de selecção do número de gavetas (1-5).
 * Retorna true se o utilizador seleccionou dentro do timeout. */
bool display_select_doors(int *doors, uint32_t timeout_ms)
{
    s_ui_finished    = false;
    s_selected_doors = 0;

    hide_standby();
    lv_obj_t *scr = lv_scr_act();

    s_active_title = lv_label_create(scr);
    lv_label_set_text(s_active_title, "Number of Drawers");
    lv_obj_set_pos(s_active_title, 4, CONTENT_Y + 4);

    /* Mapa de botões em duas colunas */
    static const char *map[] = {"1", "2", "\n", "3", "4", "\n", "5", ""};

    lv_obj_t *btnm = lv_btnmatrix_create(scr);
    lv_btnmatrix_set_map(btnm, map);
    lv_obj_set_size(btnm, LCD_H_RES, CONTENT_H - 32);
    lv_obj_set_pos(btnm, 0, CONTENT_Y + 28);
    lv_obj_set_style_text_font(btnm, &lv_font_montserrat_28, LV_PART_MAIN);
    lv_obj_set_style_text_font(btnm, &lv_font_montserrat_28, LV_PART_ITEMS);
    lv_obj_set_style_bg_color(btnm, lv_color_hex(0xffffff), LV_PART_ITEMS);
    lv_obj_set_style_text_color(btnm, lv_color_hex(0x000000), LV_PART_ITEMS);
    lv_obj_set_style_bg_color(btnm, lv_color_hex(0xffffff), LV_PART_ITEMS | LV_STATE_CHECKED);
    lv_obj_set_style_bg_color(btnm, lv_color_hex(0xffffff), LV_PART_ITEMS | LV_STATE_PRESSED);
    lv_obj_add_event_cb(btnm, door_btn_cb, LV_EVENT_VALUE_CHANGED, NULL);
    s_active_widget1 = btnm;

    uint64_t start = esp_timer_get_time() / 1000;
    while (!s_ui_finished) {
        display_process();
        if ((esp_timer_get_time() / 1000) - start > timeout_ms) {
            show_standby_content();
            return false;
        }
        vTaskDelay(pdMS_TO_TICKS(10));
    }

    *doors = s_selected_doors;
    show_standby_content();
    return true;
}

/* --------------------------------------------------------------------------
 * Ecrã de selecção de gaveta (após leitura de cartão válido)
 * -------------------------------------------------------------------------- */

/* Callback dos botões de selecção de gaveta */
static void drawer_btn_cb(lv_event_t *e)
{
    lv_obj_t *btn = lv_event_get_target(e);
    uint16_t  id  = lv_btnmatrix_get_selected_btn(btn);
    if (id == LV_BTNMATRIX_BTN_NONE) return;
    s_selected_drawer = atoi(lv_btnmatrix_get_btn_text(btn, id));
    s_ui_finished     = true;
}

/* Apresenta os botões de selecção de gaveta (1 a max_drawers).
 * Layout em duas colunas. Retorna true se seleccionado dentro do timeout. */
bool display_select_drawer(int max_drawers, int *drawer_id, uint32_t timeout_ms)
{
    if (max_drawers < 1) max_drawers = 1;
    if (max_drawers > 5) max_drawers = 5;

    s_ui_finished     = false;
    s_selected_drawer = 0;

    /* Preenche as labels dos botões com os números de gaveta */
    for (int i = 0; i < max_drawers; i++) {
        if (i > 9) break;
        snprintf(s_drawer_labels[i], sizeof(s_drawer_labels[i]), "%d", i + 1);
    }

    /* Constrói o mapa em duas colunas com separadores de linha */
    int idx = 0;
    for (int i = 0; i < max_drawers; i++) {
        s_drawer_map[idx++] = s_drawer_labels[i];
        if ((i % 2 == 1) && (i < max_drawers - 1)) s_drawer_map[idx++] = "\n";
    }
    s_drawer_map[idx] = "";

    hide_standby();
    lv_obj_t *scr = lv_scr_act();

    s_active_title = lv_label_create(scr);
    lv_label_set_text(s_active_title, "Select Drawer");
    lv_obj_set_style_text_color(s_active_title, lv_color_hex(0xffffff), LV_PART_MAIN);
    lv_obj_set_pos(s_active_title, 4, CONTENT_Y + 4);

    lv_obj_t *btnm = lv_btnmatrix_create(scr);
    lv_btnmatrix_set_map(btnm, s_drawer_map);
    lv_obj_set_size(btnm, LCD_H_RES, CONTENT_H - 32);
    lv_obj_set_pos(btnm, 0, CONTENT_Y + 28);
    lv_obj_set_style_text_font(btnm, &lv_font_montserrat_28, LV_PART_ITEMS);
    lv_obj_set_style_bg_color(btnm, lv_color_hex(0xffffff), LV_PART_ITEMS);
    lv_obj_set_style_text_color(btnm, lv_color_hex(0x000000), LV_PART_ITEMS);
    lv_obj_set_style_bg_color(btnm, lv_color_hex(0xffffff), LV_PART_ITEMS | LV_STATE_CHECKED);
    lv_obj_set_style_bg_color(btnm, lv_color_hex(0xffffff), LV_PART_ITEMS | LV_STATE_PRESSED);
    lv_obj_add_event_cb(btnm, drawer_btn_cb, LV_EVENT_VALUE_CHANGED, NULL);
    s_active_widget1 = btnm;

    uint64_t start = esp_timer_get_time() / 1000;
    while (!s_ui_finished) {
        display_process();
        if ((esp_timer_get_time() / 1000) - start > timeout_ms) {
            show_standby_content();
            return false;
        }
        vTaskDelay(pdMS_TO_TICKS(10));
    }

    *drawer_id = s_selected_drawer;
    show_standby_content();
    return true;
}

/* --------------------------------------------------------------------------
 * Funções auxiliares de hardware
 * -------------------------------------------------------------------------- */

/* Garante que todos os CS do barramento SPI estão desactivados antes da inicialização */
static void spi_devices_deselect_all(void)
{
    gpio_set_direction(PIN_NUM_LCD_CS,   GPIO_MODE_OUTPUT);
    gpio_set_direction(PIN_NUM_TOUCH_CS, GPIO_MODE_OUTPUT);
    gpio_set_direction(PIN_SD_CS,        GPIO_MODE_OUTPUT);
    gpio_set_level(PIN_NUM_LCD_CS,   1);
    gpio_set_level(PIN_NUM_TOUCH_CS, 1);
    gpio_set_level(PIN_SD_CS,        1);
    vTaskDelay(pdMS_TO_TICKS(50));
}

/* Callback do timer de tick do LVGL — chamado a cada 2ms */
static void lv_tick_task(void *arg)
{
    lv_tick_inc(2);
}

/* Callback de fim de transferência DMA — notifica o LVGL que o flush terminou */
static bool notify_lvgl_flush_ready(esp_lcd_panel_io_handle_t panel_io, esp_lcd_panel_io_event_data_t *edata, void *user_ctx)
{
    lv_disp_flush_ready((lv_disp_drv_t *)user_ctx);
    return false;
}

/* Callback de flush do LVGL — envia o framebuffer para o LCD via DMA */
static void lvgl_flush_cb(lv_disp_drv_t *drv, const lv_area_t *area, lv_color_t *color_map)
{
    esp_lcd_panel_draw_bitmap((esp_lcd_panel_handle_t)drv->user_data, area->x1, area->y1, area->x2 + 1, area->y2 + 1, color_map);
}

/* Envia um comando SPI ao XPT2046 e retorna o valor de 12 bits lido */
static uint16_t xpt2046_read_cmd(spi_device_handle_t spi, uint8_t cmd)
{
    uint8_t data[3] = {cmd, 0, 0};
    spi_transaction_t t = {.length = 24, .tx_buffer = data, .rx_buffer = data};
    if (spi_device_transmit(spi, &t) != ESP_OK) return 0;
    return ((data[1] << 8) | data[2]) >> 3;
}

/* Callback de leitura do touch — converte coordenadas raw para pixels LCD */
static void touchpad_read_cb(lv_indev_drv_t *indev_driver, lv_indev_data_t *data)
{
    spi_device_handle_t spi = (spi_device_handle_t)indev_driver->user_data;
    if (gpio_get_level(PIN_NUM_TOUCH_IRQ) == 0) {
        uint16_t raw_x = xpt2046_read_cmd(spi, 0x90);
        uint16_t raw_y = xpt2046_read_cmd(spi, 0xD0);
        int32_t lcd_x  = (raw_y - TOUCH_MIN_Y) * LCD_H_RES / (TOUCH_MAX_Y - TOUCH_MIN_Y);
        int32_t lcd_y  = (raw_x - TOUCH_MIN_X) * LCD_V_RES / (TOUCH_MAX_X - TOUCH_MIN_X);
        data->point.x  = LCD_H_RES - lcd_x;
        data->point.y  = lcd_y;
        data->state    = LV_INDEV_STATE_PR;
    } else {
        data->state = LV_INDEV_STATE_REL;
    }
}

/* Monta o cartão SD no barramento SPI partilhado com o LCD */
static esp_err_t mount_sdcard(void)
{
    spi_devices_deselect_all();

    sdspi_device_config_t slot_config = SDSPI_DEVICE_CONFIG_DEFAULT();
    slot_config.host_id = SHARED_SPI_HOST;
    slot_config.gpio_cs = PIN_SD_CS;

    sdmmc_host_t host = SDSPI_HOST_DEFAULT();
    host.slot         = SHARED_SPI_HOST;
    host.max_freq_khz = 8000;

    esp_vfs_fat_sdmmc_mount_config_t mount_config = {
        .format_if_mount_failed = false,
        .max_files              = 5,
        .allocation_unit_size   = 16 * 1024,
    };

    esp_err_t ret = esp_vfs_fat_sdspi_mount("/sdcard", &host, &slot_config, &mount_config, &s_card);
    if (ret != ESP_OK) return ret;
    sdmmc_card_print_info(stdout, s_card);
    return ESP_OK;
}

/* --------------------------------------------------------------------------
 * display_init
 *
 * Inicializa o barramento SPI, o SD, o LCD ILI9341, o touch XPT2046
 * e a biblioteca LVGL. Cria a barra de estado persistente e o conteúdo
 * de standby inicial.
 * -------------------------------------------------------------------------- */
esp_err_t display_init(void)
{
    if (s_display_ready) return ESP_OK;
    ESP_LOGI(TAG, "Init display");

    /* Inicialização do barramento SPI partilhado */
    spi_bus_config_t buscfg = {
        .mosi_io_num     = PIN_NUM_MOSI,
        .miso_io_num     = PIN_NUM_MISO,
        .sclk_io_num     = PIN_NUM_SCLK,
        .quadwp_io_num   = -1,
        .quadhd_io_num   = -1,
        .max_transfer_sz = LCD_H_RES * 80 * sizeof(uint16_t),
    };
    ESP_ERROR_CHECK(spi_bus_initialize(SHARED_SPI_HOST, &buscfg, SPI_DMA_CH_AUTO));
    ESP_ERROR_CHECK(mount_sdcard());

    /* Inicialização do painel LCD ILI9341 */
    esp_lcd_panel_io_handle_t io_handle;
    esp_lcd_panel_io_spi_config_t io_config = {
        .dc_gpio_num         = PIN_NUM_LCD_DC,
        .cs_gpio_num         = PIN_NUM_LCD_CS,
        .pclk_hz             = 16000000,
        .lcd_cmd_bits        = 8,
        .lcd_param_bits      = 8,
        .spi_mode            = 0,
        .trans_queue_depth   = 10,
        .on_color_trans_done = notify_lvgl_flush_ready,
        .user_ctx            = &disp_drv,
    };
    ESP_ERROR_CHECK(esp_lcd_new_panel_io_spi((esp_lcd_spi_bus_handle_t)SHARED_SPI_HOST, &io_config, &io_handle));

    esp_lcd_panel_dev_config_t panel_config = {
        .reset_gpio_num = PIN_NUM_LCD_RST,
        .rgb_endian     = LCD_RGB_ENDIAN_BGR,
        .bits_per_pixel = 16,
    };
    ESP_ERROR_CHECK(esp_lcd_new_panel_ili9341(io_handle, &panel_config, &panel_handle));
    ESP_ERROR_CHECK(esp_lcd_panel_reset(panel_handle));
    ESP_ERROR_CHECK(esp_lcd_panel_init(panel_handle));
    ESP_ERROR_CHECK(esp_lcd_panel_mirror(panel_handle, true, false));
    ESP_ERROR_CHECK(esp_lcd_panel_disp_on_off(panel_handle, true));

    /* Inicialização do touch XPT2046 */
    gpio_config_t irq_cfg = {
        .pin_bit_mask = (1ULL << PIN_NUM_TOUCH_IRQ),
        .mode         = GPIO_MODE_INPUT,
        .pull_up_en   = GPIO_PULLUP_ENABLE,
    };
    gpio_config(&irq_cfg);

    spi_device_interface_config_t devcfg = {
        .clock_speed_hz = 2000000,
        .mode           = 0,
        .spics_io_num   = PIN_NUM_TOUCH_CS,
        .queue_size     = 3,
    };
    ESP_ERROR_CHECK(spi_bus_add_device(SHARED_SPI_HOST, &devcfg, &touch_spi_handle));

    /* Inicialização do LVGL e dos buffers de renderização */
    lv_init();
    lv_color_t *buf1 = malloc(LCD_H_RES * 40 * sizeof(lv_color_t));
    lv_color_t *buf2 = malloc(LCD_H_RES * 40 * sizeof(lv_color_t));
    assert(buf1); assert(buf2);

    static lv_disp_draw_buf_t disp_buf;
    lv_disp_draw_buf_init(&disp_buf, buf1, buf2, LCD_H_RES * 40);

    lv_disp_drv_init(&disp_drv);
    disp_drv.hor_res   = LCD_H_RES;
    disp_drv.ver_res   = LCD_V_RES;
    disp_drv.flush_cb  = lvgl_flush_cb;
    disp_drv.draw_buf  = &disp_buf;
    disp_drv.user_data = panel_handle;
    lv_disp_drv_register(&disp_drv);

    lv_indev_drv_init(&indev_drv);
    indev_drv.type      = LV_INDEV_TYPE_POINTER;
    indev_drv.read_cb   = touchpad_read_cb;
    indev_drv.user_data = touch_spi_handle;
    lv_indev_drv_register(&indev_drv);

    /* Timer de tick do LVGL — período de 2ms */
    const esp_timer_create_args_t timer_args = {.callback = lv_tick_task, .name = "lvgl"};
    esp_timer_handle_t timer;
    ESP_ERROR_CHECK(esp_timer_create(&timer_args, &timer));
    ESP_ERROR_CHECK(esp_timer_start_periodic(timer, 2000));

    /* Criação da barra de estado persistente */
    lv_obj_t *scr = lv_scr_act();
    lv_obj_set_style_bg_color(scr, lv_color_hex(0x000000), LV_PART_MAIN);
    lv_obj_set_style_bg_opa(scr,   LV_OPA_COVER,           LV_PART_MAIN);

    s_status_bar = lv_obj_create(scr);
    lv_obj_set_size(s_status_bar, LCD_H_RES, STATUS_H);
    lv_obj_set_pos(s_status_bar, 0, 0);
    lv_obj_set_style_bg_color(s_status_bar,     lv_color_hex(0xffffff), LV_PART_MAIN);
    lv_obj_set_style_bg_opa(s_status_bar,       LV_OPA_COVER,           LV_PART_MAIN);
    lv_obj_set_style_border_width(s_status_bar, 0,                      LV_PART_MAIN);
    lv_obj_set_style_radius(s_status_bar,       0,                      LV_PART_MAIN);
    lv_obj_set_style_pad_all(s_status_bar,      0,                      LV_PART_MAIN);
    lv_obj_clear_flag(s_status_bar, LV_OBJ_FLAG_SCROLLABLE);

    s_status_label = lv_label_create(s_status_bar);
    lv_label_set_text(s_status_label, "Initialising...");
    lv_obj_set_style_text_color(s_status_label, lv_color_hex(0x000000), LV_PART_MAIN);
    lv_obj_set_style_text_font(s_status_label, &lv_font_montserrat_16, LV_PART_MAIN);
    lv_obj_align(s_status_label, LV_ALIGN_LEFT_MID, 6, 0);

    /* Apresenta o conteúdo de standby inicial */
    show_standby_content();

    // Create the 1-second clock timer (LVGL manages this loop internally)
    lv_timer_create(standby_clock_timer_cb, 1000, NULL);

    s_display_ready = true;
    ESP_LOGI(TAG, "Display ready");
    return ESP_OK;
}

/* --------------------------------------------------------------------------
 * display_process
 *
 * Processa os timers e eventos pendentes do LVGL. Deve ser chamado
 * periodicamente no loop de qualquer ecrã interactivo.
 * -------------------------------------------------------------------------- */
void display_process(void)
{
    lv_timer_handler();
}

/* --------------------------------------------------------------------------
 * display_ready
 *
 * Retorna true se o ecrã foi inicializado com sucesso.
 * -------------------------------------------------------------------------- */
bool display_ready(void)
{
    return s_display_ready;
}
