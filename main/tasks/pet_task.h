#pragma once

#include <stdbool.h>
#include <stdint.h>
#include "esp_err.h"
#include "pet/pet_state.h"

esp_err_t pet_task_start(void);
void pet_lock(void);
void pet_unlock(void);
pet_t *pet_get(void);
void pet_snapshot(pet_t *out);
void pet_task_set_time_scale(uint16_t scale);
uint16_t pet_task_time_scale(void);
void pet_task_fast_forward(uint32_t seconds);
void pet_task_request_save(void);
void pet_task_reset(void);
esp_err_t pet_task_save_now(void);
esp_err_t pet_task_erase_save(void);
void pet_task_print_status(void);
uint32_t pet_task_tick_count(void);
