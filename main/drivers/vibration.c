#include "vibration.h"

#include <string.h>
#include "driver/ledc.h"
#include "esp_timer.h"
#include "freertos/FreeRTOS.h"

static ledc_channel_t s_channel;
static uint32_t s_max_duty;
static uint8_t s_min_pct;
static bool s_ready;
static esp_timer_handle_t s_timer;
static vib_step_t s_steps[VIB_MAX_STEPS];
static uint8_t s_count;
static uint8_t s_index;
static volatile bool s_active;
static volatile int64_t s_last_active_us;
static portMUX_TYPE s_lock = portMUX_INITIALIZER_UNLOCKED;

static void apply(uint8_t pct)
{
    uint32_t duty = 0;
    if (pct > 0) {
        if (pct > 100) {
            pct = 100;
        }
        uint32_t out_pct = s_min_pct + (100u - s_min_pct) * pct / 100;
        duty = s_max_duty * out_pct / 100;
    }
    ledc_set_duty(LEDC_LOW_SPEED_MODE, s_channel, duty);
    ledc_update_duty(LEDC_LOW_SPEED_MODE, s_channel);
    s_active = pct > 0;
    if (pct > 0) {
        s_last_active_us = esp_timer_get_time();
    }
}

static void next_step(void *arg)
{
    (void)arg;
    portENTER_CRITICAL(&s_lock);
    uint8_t idx = s_index;
    uint8_t count = s_count;
    vib_step_t step = s_steps[idx < VIB_MAX_STEPS ? idx : 0];
    if (idx < count) {
        s_index++;
    }
    portEXIT_CRITICAL(&s_lock);
    if (idx >= count) {
        apply(0);
        s_last_active_us = esp_timer_get_time();
        return;
    }
    apply(step.duty_pct);
    esp_timer_start_once(s_timer, (uint64_t)step.ms * 1000);
}

esp_err_t vibration_init(int gpio, int ledc_timer, int ledc_channel, uint32_t freq_hz, int duty_bits, uint8_t min_duty_pct)
{
    ledc_timer_config_t tcfg = {
        .speed_mode = LEDC_LOW_SPEED_MODE,
        .duty_resolution = (ledc_timer_bit_t)duty_bits,
        .timer_num = (ledc_timer_t)ledc_timer,
        .freq_hz = freq_hz,
        .clk_cfg = LEDC_AUTO_CLK,
    };
    esp_err_t err = ledc_timer_config(&tcfg);
    if (err != ESP_OK) {
        return err;
    }
    ledc_channel_config_t ccfg = {
        .gpio_num = gpio,
        .speed_mode = LEDC_LOW_SPEED_MODE,
        .channel = (ledc_channel_t)ledc_channel,
        .timer_sel = (ledc_timer_t)ledc_timer,
        .duty = 0,
        .hpoint = 0,
    };
    err = ledc_channel_config(&ccfg);
    if (err != ESP_OK) {
        return err;
    }
    s_channel = (ledc_channel_t)ledc_channel;
    s_max_duty = (1u << duty_bits) - 1;
    s_min_pct = min_duty_pct > 100 ? 100 : min_duty_pct;
    esp_timer_create_args_t targs = {
        .callback = next_step,
        .name = "vib",
    };
    err = esp_timer_create(&targs, &s_timer);
    if (err != ESP_OK) {
        return err;
    }
    s_ready = true;
    return ESP_OK;
}

esp_err_t vibration_set(uint8_t duty_pct)
{
    if (!s_ready) {
        return ESP_ERR_INVALID_STATE;
    }
    esp_timer_stop(s_timer);
    portENTER_CRITICAL(&s_lock);
    s_count = 0;
    s_index = 0;
    portEXIT_CRITICAL(&s_lock);
    apply(duty_pct);
    return ESP_OK;
}

esp_err_t vibration_play(const vib_step_t *steps, uint8_t count)
{
    if (!s_ready) {
        return ESP_ERR_INVALID_STATE;
    }
    if (count > VIB_MAX_STEPS) {
        count = VIB_MAX_STEPS;
    }
    esp_timer_stop(s_timer);
    portENTER_CRITICAL(&s_lock);
    memcpy(s_steps, steps, count * sizeof(vib_step_t));
    s_count = count;
    s_index = 0;
    portEXIT_CRITICAL(&s_lock);
    next_step(NULL);
    return ESP_OK;
}

void vibration_stop(void)
{
    vibration_set(0);
}

bool vibration_is_active(void)
{
    return s_active;
}

int64_t vibration_last_active_us(void)
{
    return s_last_active_us;
}
