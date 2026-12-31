#pragma once

#include <stdbool.h>
#include <stddef.h>
#include <stdint.h>
#include "esp_err.h"
#include "driver/i2c_master.h"

typedef struct {
    uint32_t transfers;
    uint32_t errors;
    uint32_t lock_timeouts;
    uint32_t max_wait_us;
} i2c_bus_stats_t;

esp_err_t i2c_bus_init(int port, int sda, int scl, uint32_t timeout_ms, uint32_t lock_wait_ms);
esp_err_t i2c_bus_add_device(uint8_t addr, uint32_t speed_hz, i2c_master_dev_handle_t *out);
bool i2c_bus_lock(uint32_t wait_ms);
void i2c_bus_unlock(void);
esp_err_t i2c_bus_probe(uint8_t addr);
int i2c_bus_scan(uint8_t *found, int max_found);
esp_err_t i2c_bus_write(i2c_master_dev_handle_t dev, const uint8_t *data, size_t len);
esp_err_t i2c_bus_write2(i2c_master_dev_handle_t dev, const uint8_t *head, size_t head_len, const uint8_t *body, size_t body_len);
esp_err_t i2c_bus_write_read(i2c_master_dev_handle_t dev, const uint8_t *wbuf, size_t wlen, uint8_t *rbuf, size_t rlen);
esp_err_t i2c_bus_write_reg(i2c_master_dev_handle_t dev, uint8_t reg, uint8_t value);
esp_err_t i2c_bus_read_regs(i2c_master_dev_handle_t dev, uint8_t reg, uint8_t *buf, size_t len);
void i2c_bus_get_stats(i2c_bus_stats_t *out);
