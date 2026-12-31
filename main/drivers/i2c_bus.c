#include "i2c_bus.h"

#include "freertos/FreeRTOS.h"
#include "freertos/semphr.h"
#include "esp_timer.h"

static i2c_master_bus_handle_t s_bus;
static SemaphoreHandle_t s_i2c_mutex;
static uint32_t s_timeout_ms = 50;
static uint32_t s_lock_wait_ms = 100;
static i2c_bus_stats_t s_stats;

esp_err_t i2c_bus_init(int port, int sda, int scl, uint32_t timeout_ms, uint32_t lock_wait_ms)
{
    if (s_bus) {
        return ESP_OK;
    }
    s_i2c_mutex = xSemaphoreCreateMutex();
    if (s_i2c_mutex == NULL) {
        return ESP_ERR_NO_MEM;
    }
    s_timeout_ms = timeout_ms;
    s_lock_wait_ms = lock_wait_ms;
    i2c_master_bus_config_t cfg = {
        .i2c_port = port,
        .sda_io_num = sda,
        .scl_io_num = scl,
        .clk_source = I2C_CLK_SRC_DEFAULT,
        .glitch_ignore_cnt = 7,
        .flags.enable_internal_pullup = true,
    };
    esp_err_t err = i2c_new_master_bus(&cfg, &s_bus);
    if (err != ESP_OK) {
        vSemaphoreDelete(s_i2c_mutex);
        s_i2c_mutex = NULL;
        s_bus = NULL;
    }
    return err;
}

esp_err_t i2c_bus_add_device(uint8_t addr, uint32_t speed_hz, i2c_master_dev_handle_t *out)
{
    if (s_bus == NULL) {
        return ESP_ERR_INVALID_STATE;
    }
    i2c_device_config_t cfg = {
        .dev_addr_length = I2C_ADDR_BIT_LEN_7,
        .device_address = addr,
        .scl_speed_hz = speed_hz,
    };
    return i2c_master_bus_add_device(s_bus, &cfg, out);
}

bool i2c_bus_lock(uint32_t wait_ms)
{
    if (s_i2c_mutex == NULL) {
        return false;
    }
    int64_t t0 = esp_timer_get_time();
    if (xSemaphoreTake(s_i2c_mutex, pdMS_TO_TICKS(wait_ms)) != pdTRUE) {
        s_stats.lock_timeouts++;
        return false;
    }
    uint32_t waited = (uint32_t)(esp_timer_get_time() - t0);
    if (waited > s_stats.max_wait_us) {
        s_stats.max_wait_us = waited;
    }
    return true;
}

void i2c_bus_unlock(void)
{
    xSemaphoreGive(s_i2c_mutex);
}

static void account(esp_err_t err)
{
    s_stats.transfers++;
    if (err != ESP_OK) {
        s_stats.errors++;
    }
}

esp_err_t i2c_bus_probe(uint8_t addr)
{
    if (!i2c_bus_lock(s_lock_wait_ms)) {
        return ESP_ERR_TIMEOUT;
    }
    esp_err_t err = i2c_master_probe(s_bus, addr, 20);
    i2c_bus_unlock();
    return err;
}

int i2c_bus_scan(uint8_t *found, int max_found)
{
    int count = 0;
    if (!i2c_bus_lock(s_lock_wait_ms)) {
        return -1;
    }
    for (uint8_t addr = 1; addr < 127; addr++) {
        if (i2c_master_probe(s_bus, addr, 10) == ESP_OK) {
            if (count < max_found) {
                found[count] = addr;
            }
            count++;
        }
    }
    i2c_bus_unlock();
    return count;
}

esp_err_t i2c_bus_write(i2c_master_dev_handle_t dev, const uint8_t *data, size_t len)
{
    if (!i2c_bus_lock(s_lock_wait_ms)) {
        return ESP_ERR_TIMEOUT;
    }
    esp_err_t err = i2c_master_transmit(dev, data, len, (int)s_timeout_ms);
    account(err);
    i2c_bus_unlock();
    return err;
}

esp_err_t i2c_bus_write2(i2c_master_dev_handle_t dev, const uint8_t *head, size_t head_len, const uint8_t *body, size_t body_len)
{
    i2c_master_transmit_multi_buffer_info_t parts[2] = {
        { .write_buffer = head, .buffer_size = head_len },
        { .write_buffer = body, .buffer_size = body_len },
    };
    if (!i2c_bus_lock(s_lock_wait_ms)) {
        return ESP_ERR_TIMEOUT;
    }
    esp_err_t err = i2c_master_multi_buffer_transmit(dev, parts, 2, (int)s_timeout_ms);
    account(err);
    i2c_bus_unlock();
    return err;
}

esp_err_t i2c_bus_write_read(i2c_master_dev_handle_t dev, const uint8_t *wbuf, size_t wlen, uint8_t *rbuf, size_t rlen)
{
    if (!i2c_bus_lock(s_lock_wait_ms)) {
        return ESP_ERR_TIMEOUT;
    }
    esp_err_t err = i2c_master_transmit_receive(dev, wbuf, wlen, rbuf, rlen, (int)s_timeout_ms);
    account(err);
    i2c_bus_unlock();
    return err;
}

esp_err_t i2c_bus_write_reg(i2c_master_dev_handle_t dev, uint8_t reg, uint8_t value)
{
    uint8_t buf[2] = { reg, value };
    return i2c_bus_write(dev, buf, sizeof(buf));
}

esp_err_t i2c_bus_read_regs(i2c_master_dev_handle_t dev, uint8_t reg, uint8_t *buf, size_t len)
{
    return i2c_bus_write_read(dev, &reg, 1, buf, len);
}

void i2c_bus_get_stats(i2c_bus_stats_t *out)
{
    *out = s_stats;
}
