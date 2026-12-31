#pragma once

#include <stdbool.h>
#include <stdint.h>
#include "esp_err.h"

typedef enum {
    BUTTON_DOWN = 0,
    BUTTON_UP,
    BUTTON_SHORT,
    BUTTON_LONG,
} button_action_t;

typedef bool (*buttons_cb_t)(uint8_t index, button_action_t action, uint32_t held_ms, void *ctx);

typedef struct {
    const int *pins;
    uint8_t count;
    uint32_t sample_period_us;
    uint8_t stable_samples;
    uint32_t long_press_ms;
    uint16_t idle_stop_samples;
    buttons_cb_t callback;
    void *ctx;
} buttons_config_t;

typedef struct {
    uint32_t edge_irqs;
    uint32_t timer_irqs;
    uint32_t timer_starts;
    uint32_t avg_isr_cycles;
    uint32_t max_isr_cycles;
} buttons_stats_t;

esp_err_t buttons_init(const buttons_config_t *cfg);
uint8_t buttons_state(void);
bool buttons_raw_pressed(uint8_t index);
void buttons_prepare_sleep(void);
void buttons_after_sleep(void);
void buttons_get_stats(buttons_stats_t *out);
