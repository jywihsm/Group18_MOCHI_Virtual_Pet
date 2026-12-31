#pragma once

#include <stdbool.h>
#include <stdint.h>
#include "esp_err.h"

#define SSD1306_WIDTH   128
#define SSD1306_HEIGHT  64
#define SSD1306_PAGES   (SSD1306_HEIGHT / 8)

typedef struct {
    uint32_t flushes;
    uint32_t pages_sent;
    uint32_t last_flush_us;
    uint32_t max_flush_us;
    uint32_t errors;
} ssd1306_stats_t;

esp_err_t ssd1306_init(uint8_t addr, uint32_t speed_hz, uint8_t column_offset);
bool ssd1306_present(void);
uint8_t *ssd1306_buffer(void);
esp_err_t ssd1306_flush(void);
esp_err_t ssd1306_flush_all(void);
esp_err_t ssd1306_set_contrast(uint8_t contrast);
esp_err_t ssd1306_display_on(bool on);
esp_err_t ssd1306_set_invert(bool invert);
void ssd1306_get_stats(ssd1306_stats_t *out);
