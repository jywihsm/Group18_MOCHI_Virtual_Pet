#pragma once

#include <stdbool.h>
#include "esp_err.h"
#include "sensor_types.h"

typedef struct {
    bool light_ok;
    bool touch_ok;
    bool mpu_ok;
    bool sound_ok;
} sensor_hw_t;

esp_err_t sensor_task_start(const sensor_hw_t *hw);
void sensor_get_snapshot(sensor_snapshot_t *out);
void sensor_request_touch_calibration(void);
void sensor_override_temperature(bool enable, float temp_c);
void sensor_prepare_sleep(void);
void sensor_after_sleep(void);
