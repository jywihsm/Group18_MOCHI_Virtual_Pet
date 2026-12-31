#include "buttons.h"

#include <string.h>
#include "driver/gpio.h"
#include "driver/gptimer.h"
#include "esp_cpu.h"
#include "freertos/FreeRTOS.h"

#define MAX_BUTTONS 8

typedef struct {
    uint8_t raw;
    uint8_t count;
    uint8_t stable;
    uint8_t long_sent;
    uint32_t held_ticks;
} btn_state_t;

static buttons_config_t s_cfg;
static int s_pins[MAX_BUTTONS];
static btn_state_t s_btn[MAX_BUTTONS];
static gptimer_handle_t s_timer;
static volatile bool s_scanning;
static volatile uint8_t s_mask;
static uint16_t s_idle;
static uint32_t s_long_ticks;
static portMUX_TYPE s_lock = portMUX_INITIALIZER_UNLOCKED;
static volatile uint32_t s_edge_irqs;
static volatile uint32_t s_timer_irqs;
static volatile uint32_t s_timer_starts;
static volatile uint64_t s_cycles_sum;
static volatile uint32_t s_cycles_max;

static void start_scan_from_isr(void)
{
    bool start = false;
    portENTER_CRITICAL_ISR(&s_lock);
    if (!s_scanning) {
        s_scanning = true;
        start = true;
    }
    portEXIT_CRITICAL_ISR(&s_lock);
    if (start) {
        s_idle = 0;
        s_timer_starts++;
        gptimer_start(s_timer);
    }
}

static void on_edge(void *arg)
{
    (void)arg;
    s_edge_irqs++;
    start_scan_from_isr();
}

static bool emit(uint8_t i, button_action_t a, uint32_t held_ms)
{
    if (s_cfg.callback) {
        return s_cfg.callback(i, a, held_ms, s_cfg.ctx);
    }
    return false;
}

static bool on_tick(gptimer_handle_t timer, const gptimer_alarm_event_data_t *edata, void *user_ctx)
{
    (void)edata;
    (void)user_ctx;
    uint32_t c0 = esp_cpu_get_cycle_count();
    bool yield = false;
    bool idle = true;
    uint8_t mask = 0;
    uint32_t period_ms = s_cfg.sample_period_us / 1000;
    for (uint8_t i = 0; i < s_cfg.count; i++) {
        btn_state_t *b = &s_btn[i];
        uint8_t pressed = gpio_get_level(s_pins[i]) == 0;
        if (pressed == b->raw) {
            if (b->count < s_cfg.stable_samples) {
                b->count++;
            }
        } else {
            b->raw = pressed;
            b->count = 1;
        }
        if (b->count >= s_cfg.stable_samples && b->stable != b->raw) {
            b->stable = b->raw;
            if (b->stable) {
                b->held_ticks = 0;
                b->long_sent = 0;
                yield |= emit(i, BUTTON_DOWN, 0);
            } else {
                uint32_t held = b->held_ticks * period_ms;
                yield |= emit(i, BUTTON_UP, held);
                if (!b->long_sent) {
                    yield |= emit(i, BUTTON_SHORT, held);
                }
            }
        }
        if (b->stable) {
            b->held_ticks++;
            if (!b->long_sent && b->held_ticks >= s_long_ticks) {
                b->long_sent = 1;
                yield |= emit(i, BUTTON_LONG, b->held_ticks * period_ms);
            }
            mask |= (uint8_t)(1u << i);
        }
        if (b->stable || b->raw || b->count < s_cfg.stable_samples) {
            idle = false;
        }
    }
    s_mask = mask;
    s_timer_irqs++;
    if (idle) {
        if (++s_idle >= s_cfg.idle_stop_samples) {
            portENTER_CRITICAL_ISR(&s_lock);
            s_scanning = false;
            gptimer_stop(timer);
            portEXIT_CRITICAL_ISR(&s_lock);
        }
    } else {
        s_idle = 0;
    }
    uint32_t dc = esp_cpu_get_cycle_count() - c0;
    s_cycles_sum += dc;
    if (dc > s_cycles_max) {
        s_cycles_max = dc;
    }
    return yield;
}

esp_err_t buttons_init(const buttons_config_t *cfg)
{
    if (cfg->count == 0 || cfg->count > MAX_BUTTONS || cfg->stable_samples == 0) {
        return ESP_ERR_INVALID_ARG;
    }
    s_cfg = *cfg;
    memcpy(s_pins, cfg->pins, cfg->count * sizeof(int));
    s_cfg.pins = s_pins;
    s_long_ticks = (cfg->long_press_ms * 1000u) / cfg->sample_period_us;
    memset(s_btn, 0, sizeof(s_btn));

    uint64_t mask = 0;
    for (uint8_t i = 0; i < cfg->count; i++) {
        mask |= 1ULL << s_pins[i];
    }
    gpio_config_t io = {
        .pin_bit_mask = mask,
        .mode = GPIO_MODE_INPUT,
        .pull_up_en = GPIO_PULLUP_ENABLE,
        .pull_down_en = GPIO_PULLDOWN_DISABLE,
        .intr_type = GPIO_INTR_ANYEDGE,
    };
    esp_err_t err = gpio_config(&io);
    if (err != ESP_OK) {
        return err;
    }

    gptimer_config_t tcfg = {
        .clk_src = GPTIMER_CLK_SRC_DEFAULT,
        .direction = GPTIMER_COUNT_UP,
        .resolution_hz = 1000000,
    };
    err = gptimer_new_timer(&tcfg, &s_timer);
    if (err != ESP_OK) {
        return err;
    }
    gptimer_alarm_config_t alarm = {
        .alarm_count = cfg->sample_period_us,
        .reload_count = 0,
        .flags.auto_reload_on_alarm = true,
    };
    err = gptimer_set_alarm_action(s_timer, &alarm);
    if (err != ESP_OK) {
        return err;
    }
    gptimer_event_callbacks_t cbs = { .on_alarm = on_tick };
    err = gptimer_register_event_callbacks(s_timer, &cbs, NULL);
    if (err != ESP_OK) {
        return err;
    }
    err = gptimer_enable(s_timer);
    if (err != ESP_OK) {
        return err;
    }

    err = gpio_install_isr_service(0);
    if (err != ESP_OK && err != ESP_ERR_INVALID_STATE) {
        return err;
    }
    for (uint8_t i = 0; i < cfg->count; i++) {
        err = gpio_isr_handler_add(s_pins[i], on_edge, NULL);
        if (err != ESP_OK) {
            return err;
        }
    }
    s_scanning = true;
    s_timer_starts++;
    return gptimer_start(s_timer);
}

uint8_t buttons_state(void)
{
    return s_mask;
}

bool buttons_raw_pressed(uint8_t index)
{
    if (index >= s_cfg.count) {
        return false;
    }
    return gpio_get_level(s_pins[index]) == 0;
}

void buttons_prepare_sleep(void)
{
    for (uint8_t i = 0; i < s_cfg.count; i++) {
        gpio_intr_disable(s_pins[i]);
        gpio_wakeup_enable(s_pins[i], GPIO_INTR_LOW_LEVEL);
    }
}

void buttons_after_sleep(void)
{
    for (uint8_t i = 0; i < s_cfg.count; i++) {
        gpio_wakeup_disable(s_pins[i]);
        gpio_set_intr_type(s_pins[i], GPIO_INTR_ANYEDGE);
        gpio_intr_enable(s_pins[i]);
    }
    portENTER_CRITICAL(&s_lock);
    bool start = !s_scanning;
    if (start) {
        s_scanning = true;
        s_idle = 0;
    }
    portEXIT_CRITICAL(&s_lock);
    if (start) {
        s_timer_starts++;
        gptimer_start(s_timer);
    }
}

void buttons_get_stats(buttons_stats_t *out)
{
    out->edge_irqs = s_edge_irqs;
    out->timer_irqs = s_timer_irqs;
    out->timer_starts = s_timer_starts;
    out->avg_isr_cycles = s_timer_irqs ? (uint32_t)(s_cycles_sum / s_timer_irqs) : 0;
    out->max_isr_cycles = s_cycles_max;
}
