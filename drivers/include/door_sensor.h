#ifndef DOOR_SENSOR_H
#define DOOR_SENSOR_H

#include <stdbool.h>

/* Número total de sensores de gaveta suportados */
#define DOOR_SENSOR_COUNT 5

/* 
 * Inicializa os GPIOs usados pelos sensores das gavetas.
 * Deve ser chamada uma vez antes de usar door_is_open().
 */
void door_sensor_init(void);

/*
 * Verifica se uma gaveta está aberta.
 *
 * drawer_id é 1-based:
 *  - drawer_id = 1 corresponde à gaveta 1
 *  - drawer_id = 2 corresponde à gaveta 2
 *
 * Retorna true se a gaveta estiver aberta.
 * Retorna false se estiver fechada ou se o ID for inválido.
 */
bool door_is_open(int drawer_id);

/*
 * Verifica se existe pelo menos uma gaveta aberta.
 *
 * Retorna true se qualquer sensor indicar porta/gaveta aberta.
 */
bool door_any_open(void);

/*
 * Retorna o número total de sensores configurados.
 */
int door_sensor_count(void);

#endif