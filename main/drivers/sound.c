#include "sound.h"

#include "driver/gpio.h"
#include "esp_timer.h"
#include "freertos/FreeRTOS.h"
#include "freertos/task.h"

static int s_gpio = -1;
static int s_active = 1;
static int64_t s_debounce_us;
static volatile int64_t s_last_us;
static volatile uint32_t s_count;
static sound_cb_t s_cb;
static void *s_ctx;

static void on_edge(void *arg)
{
    (void)arg;
    int64_t now = esp_timer_get_time();
    if (now - s_last_us < s_debounce_us) {
        return;
    }
    s_last_us = now;
    s_count++;
    if (s_cb && s_cb(s_ctx)) {
        portYIELD_FROM_ISR();
    }
}

static gpio_int_type_t edge_type(void)
{
    return s_active ? GPIO_INTR_POSEDGE : GPIO_INTR_NEGEDGE;
}

esp_err_t sound_init(int gpio, int active_level, uint32_t debounce_ms, sound_cb_t cb, void *ctx)
{
    s_gpio = gpio;
    s_cb = cb;
    s_ctx = ctx;
    s_debounce_us = (int64_t)debounce_ms * 1000;
    gpio_config_t io = {
        .pin_bit_mask = 1ULL << gpio,
        .mode = GPIO_MODE_INPUT,
        .pull_up_en = GPIO_PULLUP_DISABLE,
        .pull_down_en = GPIO_PULLDOWN_DISABLE,
        .intr_type = GPIO_INTR_DISABLE,
    };
    esp_err_t err = gpio_config(&io);
    if (err != ESP_OK) {
        return err;
    }
    if (active_level < 0) {
        int highs = 0;
        for (int i = 0; i < 40; i++) {
            highs += gpio_get_level(gpio);
            vTaskDelay(pdMS_TO_TICKS(1));
        }
        s_active = (highs > 20) ? 0 : 1;
    } else {
        s_active = active_level ? 1 : 0;
    }
    err = gpio_set_intr_type(gpio, edge_type());
    if (err != ESP_OK) {
        return err;
    }
    err = gpio_install_isr_service(0);
    if (err != ESP_OK && err != ESP_ERR_INVALID_STATE) {
        return err;
    }
    err = gpio_isr_handler_add(gpio, on_edge, NULL);
    if (err != ESP_OK) {
        return err;
    }
    return gpio_intr_enable(gpio);
}

int sound_active_level(void)
{
    return s_active;
}

int sound_level(void)
{
    return s_gpio >= 0 ? gpio_get_level(s_gpio) : -1;
}

uint32_t sound_trigger_count(void)
{
    return s_count;
}

void sound_prepare_sleep(void)
{
    if (s_gpio < 0) {
        return;
    }
    gpio_intr_disable(s_gpio);
    gpio_wakeup_enable(s_gpio, s_active ? GPIO_INTR_HIGH_LEVEL : GPIO_INTR_LOW_LEVEL);
}

void sound_after_sleep(void)
{
    if (s_gpio < 0) {
        return;
    }
    gpio_wakeup_disable(s_gpio);
    gpio_set_intr_type(s_gpio, edge_type());
    s_last_us = esp_timer_get_time();
    gpio_intr_enable(s_gpio);
}
