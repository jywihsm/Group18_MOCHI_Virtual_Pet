#include "light.h"

#include "esp_adc/adc_cali.h"
#include "esp_adc/adc_cali_scheme.h"
#include "esp_adc/adc_oneshot.h"

#define OVERSAMPLE 4

static adc_oneshot_unit_handle_t s_unit;
static adc_cali_handle_t s_cali;
static adc_channel_t s_channel;
static float s_alpha;
static float s_ema = -1.0f;

esp_err_t light_init(int adc1_channel, float ema_alpha, bool *calibrated)
{
    s_channel = (adc_channel_t)adc1_channel;
    s_alpha = ema_alpha;
    adc_oneshot_unit_init_cfg_t unit_cfg = {
        .unit_id = ADC_UNIT_1,
        .ulp_mode = ADC_ULP_MODE_DISABLE,
    };
    esp_err_t err = adc_oneshot_new_unit(&unit_cfg, &s_unit);
    if (err != ESP_OK) {
        return err;
    }
    adc_oneshot_chan_cfg_t chan_cfg = {
        .atten = ADC_ATTEN_DB_12,
        .bitwidth = ADC_BITWIDTH_12,
    };
    err = adc_oneshot_config_channel(s_unit, s_channel, &chan_cfg);
    if (err != ESP_OK) {
        return err;
    }
    adc_cali_line_fitting_config_t cali_cfg = {
        .unit_id = ADC_UNIT_1,
        .atten = ADC_ATTEN_DB_12,
        .bitwidth = ADC_BITWIDTH_12,
    };
    if (adc_cali_create_scheme_line_fitting(&cali_cfg, &s_cali) != ESP_OK) {
        s_cali = NULL;
    }
    if (calibrated) {
        *calibrated = (s_cali != NULL);
    }
    return ESP_OK;
}

esp_err_t light_read(light_reading_t *out)
{
    int sum = 0;
    for (int i = 0; i < OVERSAMPLE; i++) {
        int raw = 0;
        esp_err_t err = adc_oneshot_read(s_unit, s_channel, &raw);
        if (err != ESP_OK) {
            return err;
        }
        sum += raw;
    }
    int raw = sum / OVERSAMPLE;
    int mv = 0;
    if (s_cali == NULL || adc_cali_raw_to_voltage(s_cali, raw, &mv) != ESP_OK) {
        mv = raw * 3300 / 4095;
    }
    if (s_ema < 0.0f) {
        s_ema = (float)mv;
    } else {
        s_ema = s_ema * (1.0f - s_alpha) + (float)mv * s_alpha;
    }
    out->raw = raw;
    out->mv = mv;
    out->mv_filtered = (int)(s_ema + 0.5f);
    return ESP_OK;
}
