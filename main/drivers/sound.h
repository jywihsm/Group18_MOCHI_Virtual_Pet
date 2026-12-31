#pragma once

#include <stdbool.h>
#include <stdint.h>
#include "esp_err.h"

typedef bool (*sound_cb_t)(void *ctx);

esp_err_t sound_init(int gpio, int active_level, uint32_t debounce_ms, sound_cb_t cb, void *ctx);
int sound_active_level(void);
int sound_level(void);
uint32_t sound_trigger_count(void);
void sound_prepare_sleep(void);
void sound_after_sleep(void);
