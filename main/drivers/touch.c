#include "touch.h"

#include "driver/touch_sens.h"
#include "freertos/FreeRTOS.h"
#include "freertos/task.h"

static touch_sensor_handle_t s_sens;
static touch_channel_handle_t s_chan;
static bool s_present;
static int s_cal_samples;
static float s_active_ratio;
static float s_release_ratio;
static float s_baseline;
static bool s_pressed;

static esp_err_t read_smooth(uint32_t *value)
{
    uint32_t data[TOUCH_SAMPLE_CFG_NUM] = { 0 };
    esp_err_t err = touch_channel_read_data(s_chan, TOUCH_CHAN_DATA_TYPE_SMOOTH, data);
    if (err == ESP_OK) {
        *value = data[0];
    }
    return err;
}

esp_err_t touch_recalibrate(void)
{
    if (!s_present) {
        return ESP_ERR_INVALID_STATE;
    }
    uint64_t sum = 0;
    int n = 0;
    for (int i = 0; i < s_cal_samples; i++) {
        uint32_t v;
        if (read_smooth(&v) == ESP_OK && v > 0) {
            sum += v;
            n++;
        }
        vTaskDelay(pdMS_TO_TICKS(10));
    }
    if (n == 0) {
        return ESP_FAIL;
    }
    s_baseline = (float)sum / n;
    s_pressed = false;
    return ESP_OK;
}

esp_err_t touch_init(int channel, int cal_samples, float active_ratio, float release_ratio)
{
    s_cal_samples = cal_samples;
    s_active_ratio = active_ratio;
    s_release_ratio = release_ratio;
    touch_sensor_sample_config_t sample_cfg[TOUCH_SAMPLE_CFG_NUM] = {
        TOUCH_SENSOR_V1_DEFAULT_SAMPLE_CONFIG(5.0, TOUCH_VOLT_LIM_L_0V5, TOUCH_VOLT_LIM_H_1V7),
    };
    touch_sensor_config_t sens_cfg = TOUCH_SENSOR_DEFAULT_BASIC_CONFIG(1, sample_cfg);
    esp_err_t err = touch_sensor_new_controller(&sens_cfg, &s_sens);
    if (err != ESP_OK) {
        return err;
    }
    touch_channel_config_t chan_cfg = {
        .abs_active_thresh = { 0 },
        .charge_speed = TOUCH_CHARGE_SPEED_7,
        .init_charge_volt = TOUCH_INIT_CHARGE_VOLT_DEFAULT,
        .group = TOUCH_CHAN_TRIG_GROUP_BOTH,
    };
    err = touch_sensor_new_channel(s_sens, channel, &chan_cfg, &s_chan);
    if (err != ESP_OK) {
        return err;
    }
    touch_sensor_filter_config_t filter_cfg = TOUCH_SENSOR_DEFAULT_FILTER_CONFIG();
    err = touch_sensor_config_filter(s_sens, &filter_cfg);
    if (err != ESP_OK) {
        return err;
    }
    err = touch_sensor_enable(s_sens);
    if (err != ESP_OK) {
        return err;
    }
    err = touch_sensor_start_continuous_scanning(s_sens);
    if (err != ESP_OK) {
        return err;
    }
    s_present = true;
    vTaskDelay(pdMS_TO_TICKS(120));
    err = touch_recalibrate();
    if (err != ESP_OK) {
        s_present = false;
    }
    return err;
}

bool touch_present(void)
{
    return s_present;
}

esp_err_t touch_poll(touch_reading_t *out)
{
    out->changed = false;
    if (!s_present) {
        out->value = 0;
        out->baseline = 0;
        out->threshold = 0;
        out->pressed = false;
        return ESP_ERR_INVALID_STATE;
    }
    uint32_t v;
    esp_err_t err = read_smooth(&v);
    if (err != ESP_OK) {
        return err;
    }
    float on_level = s_baseline * s_active_ratio;
    float off_level = s_baseline * s_release_ratio;
    bool pressed = s_pressed;
    if (!s_pressed && v < on_level) {
        pressed = true;
    } else if (s_pressed && v > off_level) {
        pressed = false;
    }
    if (!pressed && v > off_level) {
        s_baseline += 0.01f * ((float)v - s_baseline);
    }
    out->changed = (pressed != s_pressed);
    s_pressed = pressed;
    out->value = v;
    out->baseline = (uint32_t)s_baseline;
    out->threshold = (uint32_t)on_level;
    out->pressed = pressed;
    return ESP_OK;
}

void touch_prepare_sleep(void)
{
    if (s_present) {
        touch_sensor_stop_continuous_scanning(s_sens);
    }
}

void touch_after_sleep(void)
{
    if (s_present) {
        touch_sensor_start_continuous_scanning(s_sens);
    }
}
