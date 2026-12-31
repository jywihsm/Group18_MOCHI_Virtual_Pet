#include "audio_i2s.h"

#include "driver/i2s_std.h"

static i2s_chan_handle_t s_tx;
static bool s_enabled;
static uint32_t s_rate;

esp_err_t audio_i2s_init(int bclk, int ws, int dout, uint32_t sample_rate, uint32_t dma_desc_num, uint32_t dma_frame_num)
{
    if (s_tx) {
        return ESP_OK;
    }
    i2s_chan_config_t chan_cfg = I2S_CHANNEL_DEFAULT_CONFIG(I2S_NUM_0, I2S_ROLE_MASTER);
    chan_cfg.dma_desc_num = dma_desc_num;
    chan_cfg.dma_frame_num = dma_frame_num;
    chan_cfg.auto_clear_after_cb = true;
    esp_err_t err = i2s_new_channel(&chan_cfg, &s_tx, NULL);
    if (err != ESP_OK) {
        return err;
    }
    i2s_std_config_t std_cfg = {
        .clk_cfg = I2S_STD_CLK_DEFAULT_CONFIG(sample_rate),
        .slot_cfg = I2S_STD_PHILIPS_SLOT_DEFAULT_CONFIG(I2S_DATA_BIT_WIDTH_16BIT, I2S_SLOT_MODE_STEREO),
        .gpio_cfg = {
            .mclk = I2S_GPIO_UNUSED,
            .bclk = bclk,
            .ws = ws,
            .dout = dout,
            .din = I2S_GPIO_UNUSED,
            .invert_flags = {
                .mclk_inv = false,
                .bclk_inv = false,
                .ws_inv = false,
            },
        },
    };
    err = i2s_channel_init_std_mode(s_tx, &std_cfg);
    if (err != ESP_OK) {
        i2s_del_channel(s_tx);
        s_tx = NULL;
        return err;
    }
    s_rate = sample_rate;
    return ESP_OK;
}

esp_err_t audio_i2s_enable(void)
{
    if (s_tx == NULL) {
        return ESP_ERR_INVALID_STATE;
    }
    if (s_enabled) {
        return ESP_OK;
    }
    esp_err_t err = i2s_channel_enable(s_tx);
    if (err == ESP_OK) {
        s_enabled = true;
    }
    return err;
}

esp_err_t audio_i2s_disable(void)
{
    if (s_tx == NULL || !s_enabled) {
        return ESP_OK;
    }
    esp_err_t err = i2s_channel_disable(s_tx);
    if (err == ESP_OK) {
        s_enabled = false;
    }
    return err;
}

bool audio_i2s_is_enabled(void)
{
    return s_enabled;
}

esp_err_t audio_i2s_write_stereo(const int16_t *frames, size_t frame_count, uint32_t timeout_ms)
{
    if (!s_enabled) {
        return ESP_ERR_INVALID_STATE;
    }
    size_t written = 0;
    return i2s_channel_write(s_tx, frames, frame_count * 2 * sizeof(int16_t), &written, timeout_ms);
}

uint32_t audio_i2s_sample_rate(void)
{
    return s_rate;
}
