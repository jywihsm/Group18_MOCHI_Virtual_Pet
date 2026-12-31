#pragma once

#include <stdbool.h>
#include <stdint.h>
#include "esp_err.h"

typedef struct {
    uint32_t value;
    uint32_t baseline;
    uint32_t threshold;
    bool pressed;
    bool changed;
} touch_reading_t;

esp_err_t touch_init(int channel, int cal_samples, float active_ratio, float release_ratio);
bool touch_present(void);
esp_err_t touch_poll(touch_reading_t *out);
esp_err_t touch_recalibrate(void);
void touch_prepare_sleep(void);
void touch_after_sleep(void);
