#ifndef TASK_DOOR_SENSOR_H
#define TASK_DOOR_SENSOR_H

/*
 * Arranca a task responsável por monitorizar os sensores das gavetas.
 *
 * active_doors define quantas gavetas podem disparar alarme.
 * Exemplo:
 *  - active_doors = 5 -> todas as gavetas podem disparar alarme
 *  - active_doors = 3 -> só as gavetas 1, 2 e 3 disparam alarme
 */
void task_door_sensor_start(int active_doors);

#endif