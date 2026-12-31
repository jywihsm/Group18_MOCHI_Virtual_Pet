#pragma once

#include <stdbool.h>
#include <stddef.h>
#include <stdint.h>
#include "esp_err.h"

esp_err_t audio_i2s_init(int bclk, int ws, int dout, uint32_t sample_rate, uint32_t dma_desc_num, uint32_t dma_frame_num);
esp_err_t audio_i2s_enable(void);
esp_err_t audio_i2s_disable(void);
bool audio_i2s_is_enabled(void);
esp_err_t audio_i2s_write_stereo(const int16_t *frames, size_t frame_count, uint32_t timeout_ms);
uint32_t audio_i2s_sample_rate(void);
