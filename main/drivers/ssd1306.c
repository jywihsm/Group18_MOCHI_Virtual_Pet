#include "ssd1306.h"

#include <string.h>
#include "esp_timer.h"
#include "freertos/FreeRTOS.h"
#include "freertos/task.h"
#include "i2c_bus.h"

#define CTRL_CMD   0x00
#define CTRL_DATA  0x40

static i2c_master_dev_handle_t s_dev;
static bool s_present;
static uint8_t s_col_offset;
static uint8_t s_fb[SSD1306_WIDTH * SSD1306_PAGES];
static uint8_t s_shadow[SSD1306_WIDTH * SSD1306_PAGES];
static bool s_shadow_valid;
static ssd1306_stats_t s_stats;

static esp_err_t send_cmds(const uint8_t *cmds, size_t n)
{
    uint8_t buf[32];
    if (n + 1 > sizeof(buf)) {
        return ESP_ERR_INVALID_SIZE;
    }
    buf[0] = CTRL_CMD;
    memcpy(&buf[1], cmds, n);
    return i2c_bus_write(s_dev, buf, n + 1);
}

esp_err_t ssd1306_init(uint8_t addr, uint32_t speed_hz, uint8_t column_offset)
{
    s_col_offset = column_offset;
    esp_err_t err = i2c_bus_probe(addr);
    if (err != ESP_OK) {
        s_present = false;
        return err;
    }
    if (s_dev == NULL) {
        err = i2c_bus_add_device(addr, speed_hz, &s_dev);
        if (err != ESP_OK) {
            return err;
        }
    }
    static const uint8_t init_seq[] = {
        0xAE,
        0xD5, 0x80,
        0xA8, 0x3F,
        0xD3, 0x00,
        0x40,
        0x8D, 0x14,
        0x20, 0x02,
        0xA1,
        0xC8,
        0xDA, 0x12,
        0x81, 0xCF,
        0xD9, 0xF1,
        0xDB, 0x40,
        0x2E,
        0xA4,
        0xA6,
    };
    err = send_cmds(init_seq, sizeof(init_seq));
    if (err != ESP_OK) {
        return err;
    }
    memset(s_fb, 0, sizeof(s_fb));
    s_shadow_valid = false;
    s_present = true;
    err = ssd1306_flush_all();
    if (err != ESP_OK) {
        return err;
    }
    static const uint8_t on = 0xAF;
    return send_cmds(&on, 1);
}

bool ssd1306_present(void)
{
    return s_present;
}

uint8_t *ssd1306_buffer(void)
{
    return s_fb;
}

static esp_err_t send_page(int page)
{
    uint8_t col = s_col_offset;
    uint8_t cmds[3] = {
        (uint8_t)(0xB0 | page),
        (uint8_t)(0x00 | (col & 0x0F)),
        (uint8_t)(0x10 | (col >> 4)),
    };
    esp_err_t err = send_cmds(cmds, sizeof(cmds));
    if (err != ESP_OK) {
        return err;
    }
    static const uint8_t data_ctrl = CTRL_DATA;
    return i2c_bus_write2(s_dev, &data_ctrl, 1, &s_fb[page * SSD1306_WIDTH], SSD1306_WIDTH);
}

static esp_err_t flush_pages(bool force)
{
    if (!s_present) {
        return ESP_ERR_INVALID_STATE;
    }
    int64_t t0 = esp_timer_get_time();
    esp_err_t result = ESP_OK;
    for (int p = 0; p < SSD1306_PAGES; p++) {
        uint8_t *src = &s_fb[p * SSD1306_WIDTH];
        uint8_t *dst = &s_shadow[p * SSD1306_WIDTH];
        if (!force && s_shadow_valid && memcmp(src, dst, SSD1306_WIDTH) == 0) {
            continue;
        }
        esp_err_t err = send_page(p);
        if (err == ESP_OK) {
            memcpy(dst, src, SSD1306_WIDTH);
            s_stats.pages_sent++;
        } else {
            s_stats.errors++;
            result = err;
        }
    }
    s_shadow_valid = (result == ESP_OK) || s_shadow_valid;
    uint32_t dt = (uint32_t)(esp_timer_get_time() - t0);
    s_stats.last_flush_us = dt;
    if (dt > s_stats.max_flush_us) {
        s_stats.max_flush_us = dt;
    }
    s_stats.flushes++;
    return result;
}

esp_err_t ssd1306_flush(void)
{
    return flush_pages(false);
}

esp_err_t ssd1306_flush_all(void)
{
    return flush_pages(true);
}

esp_err_t ssd1306_set_contrast(uint8_t contrast)
{
    if (!s_present) {
        return ESP_ERR_INVALID_STATE;
    }
    uint8_t cmds[2] = { 0x81, contrast };
    return send_cmds(cmds, sizeof(cmds));
}

esp_err_t ssd1306_display_on(bool on)
{
    if (!s_present) {
        return ESP_ERR_INVALID_STATE;
    }
    uint8_t cmd = on ? 0xAF : 0xAE;
    return send_cmds(&cmd, 1);
}

esp_err_t ssd1306_set_invert(bool invert)
{
    if (!s_present) {
        return ESP_ERR_INVALID_STATE;
    }
    uint8_t cmd = invert ? 0xA7 : 0xA6;
    return send_cmds(&cmd, 1);
}

void ssd1306_get_stats(ssd1306_stats_t *out)
{
    *out = s_stats;
}
