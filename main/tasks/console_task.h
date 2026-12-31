#pragma once

#include "esp_err.h"

esp_err_t console_task_start(void);
void console_print_stats(void);
void console_print_sensors(void);
