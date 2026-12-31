#pragma once

#include <stdint.h>

typedef struct {
    uint8_t light_ok;
    uint8_t touch_ok;
    uint8_t mpu_ok;
    uint8_t sound_ok;
    int light_raw;
    int light_mv;
    int light_mv_filtered;
    uint8_t dark;
    uint8_t touch_pressed;
    uint8_t upside_down;
    uint8_t climate;
    uint32_t touch_value;
    uint32_t touch_baseline;
    uint32_t touch_threshold;
    float ax;
    float ay;
    float az;
    float temp_c;
    float last_shake_g;
    uint8_t last_shake_hard;
    uint8_t last_shake_swings;
    uint8_t sound_active_level;
    int8_t sound_level;
    uint32_t shakes;
    uint32_t motion_irqs;
    uint32_t motion_poll_hits;
    uint32_t touches;
    uint32_t claps;
    uint32_t period_ms;
    uint32_t loops;
} sensor_snapshot_t;
