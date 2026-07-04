#include "door_sensor.h"
#include "driver/gpio.h"

/* Pinos GPIO de cada sensor */
#define DOOR_SENSOR_1_GPIO_PIN  15
#define DOOR_SENSOR_2_GPIO_PIN  34
#define DOOR_SENSOR_3_GPIO_PIN  35
#define DOOR_SENSOR_4_GPIO_PIN  36
#define DOOR_SENSOR_5_GPIO_PIN  39

/* Mapeamento dos pinos GPIO para cada sensor */
static const int s_sensor_pins[DOOR_SENSOR_COUNT] = {
    DOOR_SENSOR_1_GPIO_PIN,
    DOOR_SENSOR_2_GPIO_PIN,
    DOOR_SENSOR_3_GPIO_PIN,
    DOOR_SENSOR_4_GPIO_PIN,
    DOOR_SENSOR_5_GPIO_PIN,
};

void door_sensor_init(void)
{
    for (int i = 0; i < DOOR_SENSOR_COUNT; i++) {
        gpio_set_direction(s_sensor_pins[i], GPIO_MODE_INPUT);

        /*
         * GPIO 34-39 não têm pull-up/pull-down interno.
         * Como o circuito usa resistências pull-up externas de 10k,
         * os pinos ficam em modo floating.
         */
        gpio_set_pull_mode(s_sensor_pins[i], GPIO_FLOATING);
    }
}

bool door_is_open(int drawer_id)
{
    if (drawer_id < 1 || drawer_id > DOOR_SENSOR_COUNT) {
        return false;
    }

    int index = drawer_id - 1;

    /*
     * Assumindo:
     * nível lógico 1 -> gaveta aberta
     * nível lógico 0 -> gaveta fechada
     */
    return gpio_get_level(s_sensor_pins[index]) == 1;
}

bool door_any_open(void)
{
    for (int drawer_id = 1; drawer_id <= DOOR_SENSOR_COUNT; drawer_id++) {
        if (door_is_open(drawer_id)) {
            return true;
        }
    }

    return false;
}

int door_sensor_count(void)
{
    return DOOR_SENSOR_COUNT;
}