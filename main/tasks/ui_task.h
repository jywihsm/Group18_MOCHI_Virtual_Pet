#pragma once

#include <stdbool.h>
#include <stdint.h>
#include "drivers/buttons.h"
#include "esp_err.h"
#include "ui/ui_model.h"

esp_err_t ui_task_start(bool display_ok, const boot_report_t *boot);
bool ui_button_isr(uint8_t index, button_action_t action, uint32_t held_ms, void *ctx);
bool ui_sound_isr(void *ctx);
void ui_get_lowpower_stats(uint32_t *count, uint64_t *total_us);
