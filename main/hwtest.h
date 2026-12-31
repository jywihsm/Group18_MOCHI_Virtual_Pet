#pragma once

#include <stdbool.h>

typedef struct {
    bool oled;
    bool mpu;
    bool light;
    bool touch;
    bool sound;
    bool vibration;
    bool i2s;
    bool buttons;
} hw_status_t;

void hwtest_run(const hw_status_t *hw);
