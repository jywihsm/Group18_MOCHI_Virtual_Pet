#pragma once

#include <stdbool.h>
#include <stdint.h>
#include "esp_err.h"

#define VIB_MAX_STEPS 16

typedef struct {
    uint8_t duty_pct;
    uint16_t ms;
} vib_step_t;

esp_err_t vibration_init(int gpio, int ledc_timer, int ledc_channel, uint32_t freq_hz, int duty_bits, uint8_t min_duty_pct);
esp_err_t vibration_set(uint8_t duty_pct);
esp_err_t vibration_play(const vib_step_t *steps, uint8_t count);
void vibration_stop(void);
bool vibration_is_active(void);
int64_t vibration_last_active_us(void);
