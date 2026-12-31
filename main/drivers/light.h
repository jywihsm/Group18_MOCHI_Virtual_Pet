#pragma once

#include <stdbool.h>
#include <stdint.h>
#include "esp_err.h"

typedef struct {
    int raw;
    int mv;
    int mv_filtered;
} light_reading_t;

esp_err_t light_init(int adc1_channel, float ema_alpha, bool *calibrated);
esp_err_t light_read(light_reading_t *out);
