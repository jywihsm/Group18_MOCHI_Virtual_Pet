#include "mpu6050.h"

#include "driver/gpio.h"
#include "freertos/FreeRTOS.h"
#include "freertos/task.h"
#include "i2c_bus.h"

#define REG_SMPLRT_DIV      0x19
#define REG_CONFIG          0x1A
#define REG_GYRO_CONFIG     0x1B
#define REG_ACCEL_CONFIG    0x1C
#define REG_MOT_THR         0x1F
#define REG_MOT_DUR         0x20
#define REG_INT_PIN_CFG     0x37
#define REG_INT_ENABLE      0x38
#define REG_INT_STATUS      0x3A
#define REG_ACCEL_XOUT_H    0x3B
#define REG_MOT_DETECT_CTRL 0x69
#define REG_PWR_MGMT_1      0x6B
#define REG_WHO_AM_I        0x75

static i2c_master_dev_handle_t s_dev;
static bool s_present;
static float s_accel_lsb_per_g = 4096.0f;
static int s_int_gpio = -1;

static esp_err_t wr(uint8_t reg, uint8_t val)
{
    return i2c_bus_write_reg(s_dev, reg, val);
}

esp_err_t mpu6050_init(uint8_t addr, uint32_t speed_hz, int accel_fs_g, uint8_t *who_am_i)
{
    s_present = false;
    esp_err_t err = i2c_bus_probe(addr);
    if (err != ESP_OK) {
        return err;
    }
    if (s_dev == NULL) {
        err = i2c_bus_add_device(addr, speed_hz, &s_dev);
        if (err != ESP_OK) {
            return err;
        }
    }
    uint8_t id = 0;
    err = i2c_bus_read_regs(s_dev, REG_WHO_AM_I, &id, 1);
    if (who_am_i) {
        *who_am_i = id;
    }
    if (err != ESP_OK) {
        return err;
    }
    err = wr(REG_PWR_MGMT_1, 0x80);
    if (err != ESP_OK) {
        return err;
    }
    vTaskDelay(pdMS_TO_TICKS(100));
    uint8_t fs_bits;
    switch (accel_fs_g) {
    case 2:
        fs_bits = 0x00;
        s_accel_lsb_per_g = 16384.0f;
        break;
    case 4:
        fs_bits = 0x08;
        s_accel_lsb_per_g = 8192.0f;
        break;
    case 16:
        fs_bits = 0x18;
        s_accel_lsb_per_g = 2048.0f;
        break;
    default:
        fs_bits = 0x10;
        s_accel_lsb_per_g = 4096.0f;
        break;
    }
    const uint8_t seq[][2] = {
        { REG_PWR_MGMT_1, 0x01 },
        { REG_SMPLRT_DIV, 9 },
        { REG_CONFIG, 0x03 },
        { REG_GYRO_CONFIG, 0x00 },
        { REG_ACCEL_CONFIG, (uint8_t)(fs_bits | 0x01) },
        { REG_INT_ENABLE, 0x00 },
    };
    for (size_t i = 0; i < sizeof(seq) / sizeof(seq[0]); i++) {
        err = wr(seq[i][0], seq[i][1]);
        if (err != ESP_OK) {
            return err;
        }
    }
    s_present = true;
    return ESP_OK;
}

bool mpu6050_present(void)
{
    return s_present;
}

esp_err_t mpu6050_config_motion_interrupt(uint8_t threshold, uint8_t duration_ms)
{
    if (!s_present) {
        return ESP_ERR_INVALID_STATE;
    }
    const uint8_t seq[][2] = {
        { REG_MOT_THR, threshold },
        { REG_MOT_DUR, duration_ms },
        { REG_MOT_DETECT_CTRL, 0x15 },
        { REG_INT_PIN_CFG, 0x20 },
        { REG_INT_ENABLE, MPU6050_INT_MOTION },
    };
    for (size_t i = 0; i < sizeof(seq) / sizeof(seq[0]); i++) {
        esp_err_t err = wr(seq[i][0], seq[i][1]);
        if (err != ESP_OK) {
            return err;
        }
    }
    uint8_t st;
    return mpu6050_read_int_status(&st);
}

esp_err_t mpu6050_attach_int_pin(int gpio, mpu6050_isr_t isr, void *arg)
{
    gpio_config_t io = {
        .pin_bit_mask = 1ULL << gpio,
        .mode = GPIO_MODE_INPUT,
        .pull_up_en = GPIO_PULLUP_DISABLE,
        .pull_down_en = GPIO_PULLDOWN_ENABLE,
        .intr_type = GPIO_INTR_POSEDGE,
    };
    esp_err_t err = gpio_config(&io);
    if (err != ESP_OK) {
        return err;
    }
    err = gpio_install_isr_service(0);
    if (err != ESP_OK && err != ESP_ERR_INVALID_STATE) {
        return err;
    }
    err = gpio_isr_handler_add(gpio, isr, arg);
    if (err == ESP_OK) {
        s_int_gpio = gpio;
    }
    return err;
}

esp_err_t mpu6050_set_int_pin_enabled(bool enabled)
{
    if (s_int_gpio < 0) {
        return ESP_ERR_INVALID_STATE;
    }
    return enabled ? gpio_intr_enable(s_int_gpio) : gpio_intr_disable(s_int_gpio);
}

esp_err_t mpu6050_read_int_status(uint8_t *status)
{
    if (!s_present) {
        return ESP_ERR_INVALID_STATE;
    }
    return i2c_bus_read_regs(s_dev, REG_INT_STATUS, status, 1);
}

static int16_t be16(const uint8_t *p)
{
    return (int16_t)((p[0] << 8) | p[1]);
}

esp_err_t mpu6050_read(mpu6050_sample_t *out)
{
    if (!s_present) {
        return ESP_ERR_INVALID_STATE;
    }
    uint8_t raw[14];
    esp_err_t err = i2c_bus_read_regs(s_dev, REG_ACCEL_XOUT_H, raw, sizeof(raw));
    if (err != ESP_OK) {
        return err;
    }
    out->ax = be16(&raw[0]) / s_accel_lsb_per_g;
    out->ay = be16(&raw[2]) / s_accel_lsb_per_g;
    out->az = be16(&raw[4]) / s_accel_lsb_per_g;
    out->temp_c = be16(&raw[6]) / 340.0f + 36.53f;
    out->gx = be16(&raw[8]) / 131.0f;
    out->gy = be16(&raw[10]) / 131.0f;
    out->gz = be16(&raw[12]) / 131.0f;
    return ESP_OK;
}

esp_err_t mpu6050_read_accel(float *ax, float *ay, float *az)
{
    if (!s_present) {
        return ESP_ERR_INVALID_STATE;
    }
    uint8_t raw[6];
    esp_err_t err = i2c_bus_read_regs(s_dev, REG_ACCEL_XOUT_H, raw, sizeof(raw));
    if (err != ESP_OK) {
        return err;
    }
    *ax = be16(&raw[0]) / s_accel_lsb_per_g;
    *ay = be16(&raw[2]) / s_accel_lsb_per_g;
    *az = be16(&raw[4]) / s_accel_lsb_per_g;
    return ESP_OK;
}
