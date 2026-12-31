#pragma once

#include <stdbool.h>
#include <stdint.h>
#include "esp_err.h"

#define MPU6050_WHO_AM_I_VALUE  0x68
#define MPU6050_INT_MOTION      0x40
#define MPU6050_INT_DATA_READY  0x01

typedef struct {
    float ax;
    float ay;
    float az;
    float gx;
    float gy;
    float gz;
    float temp_c;
} mpu6050_sample_t;

typedef void (*mpu6050_isr_t)(void *arg);

esp_err_t mpu6050_init(uint8_t addr, uint32_t speed_hz, int accel_fs_g, uint8_t *who_am_i);
bool mpu6050_present(void);
esp_err_t mpu6050_config_motion_interrupt(uint8_t threshold, uint8_t duration_ms);
esp_err_t mpu6050_attach_int_pin(int gpio, mpu6050_isr_t isr, void *arg);
esp_err_t mpu6050_set_int_pin_enabled(bool enabled);
esp_err_t mpu6050_read_int_status(uint8_t *status);
esp_err_t mpu6050_read(mpu6050_sample_t *out);
esp_err_t mpu6050_read_accel(float *ax, float *ay, float *az);
