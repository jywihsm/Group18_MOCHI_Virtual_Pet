#include "hwtest.h"

#include <math.h>
#include <stdio.h>
#include <string.h>
#include "app_config.h"
#include "app_shared.h"
#include "drivers/buttons.h"
#include "drivers/i2c_bus.h"
#include "drivers/light.h"
#include "drivers/mpu6050.h"
#include "drivers/oled_gfx.h"
#include "drivers/sound.h"
#include "drivers/ssd1306.h"
#include "drivers/touch.h"
#include "drivers/vibration.h"
#include "freertos/FreeRTOS.h"
#include "freertos/task.h"
#include "pet/sounds.h"
#include "tasks/audio_task.h"

#define HWTEST_PERIOD_MS 100
#define HWTEST_PRINT_MS  500

static const vib_step_t VIB_TEST[] = { { 100, 150 }, { 0, 100 }, { 70, 150 }, { 0, 100 }, { 40, 250 } };
static const char *BTN_NAMES[BTN_COUNT] = { "K1-LEFT", "K2-RIGHT", "K3-OK", "K4-BACK" };

static void scan_bus(char *summary, size_t n)
{
    uint8_t found[16];
    int count = i2c_bus_scan(found, 16);
    app_log_lock();
    printf("[hwtest] I2C scan: %d device(s)", count);
    for (int i = 0; i < count && i < 16; i++) {
        printf(" 0x%02X", found[i]);
    }
    printf("\n");
    app_log_unlock();
    snprintf(summary, n, "I2C:%d dev", count);
}

void hwtest_run(const hw_status_t *hw)
{
    printf("\n========== HARDWARE TEST MODE ==========\n");
    printf(" K1 = vibration pattern   K2 = tone sweep\n");
    printf(" K3 = play music          K4 = I2C scan\n");
    printf(" clap / touch / shake / cover the light sensor and watch the values\n");
    printf("========================================\n");
    audio_task_start(hw->i2s);
    audio_set_volume(2);
    if (hw->oled) {
        gfx_bind(ssd1306_buffer());
    }
    char i2c_summary[16];
    scan_bus(i2c_summary, sizeof(i2c_summary));
    char last_event[22] = "press a key";
    uint32_t claps = 0;
    uint32_t touches = 0;
    uint32_t last_print = 0;
    float shake_peak = 0.0f;
    bool touch_was = false;
    int tone_step = 0;
    int music = 0;
    TickType_t wake = xTaskGetTickCount();

    for (;;) {
        app_event_t ev;
        while (xQueueReceive(g_input_event_queue, &ev, 0) == pdTRUE) {
            if (ev.type == EV_BUTTON) {
                uint8_t idx = ev.arg & 0x0F;
                button_action_t act = (button_action_t)(ev.arg >> 4);
                if (idx >= BTN_COUNT) {
                    continue;
                }
                if (act == BUTTON_DOWN) {
                    app_log_lock();
                    printf("[hwtest] %s DOWN (ISR->task %lu us)\n", BTN_NAMES[idx], (unsigned long)(app_now_us32() - ev.stamp_us));
                    app_log_unlock();
                } else if (act == BUTTON_SHORT || act == BUTTON_LONG) {
                    app_log_lock();
                    printf("[hwtest] %s %s %d ms\n", BTN_NAMES[idx], act == BUTTON_LONG ? "LONG" : "SHORT", (int)ev.value);
                    app_log_unlock();
                    if (act == BUTTON_LONG) {
                        continue;
                    }
                    switch (idx) {
                    case BTN_LEFT:
                        vibration_play(VIB_TEST, sizeof(VIB_TEST) / sizeof(VIB_TEST[0]));
                        snprintf(last_event, sizeof(last_event), "K1 vibration");
                        break;
                    case BTN_RIGHT: {
                        static const uint16_t tones[] = { 262, 330, 392, 523, 784, 1047 };
                        uint16_t f = tones[tone_step % 6];
                        tone_step++;
                        audio_tone(f, 400);
                        snprintf(last_event, sizeof(last_event), "K2 tone %u Hz", (unsigned)f);
                        break;
                    }
                    case BTN_OK:
                        audio_play_music(music % MUSIC_COUNT);
                        snprintf(last_event, sizeof(last_event), "K3 %s", music_name(music % MUSIC_COUNT));
                        music++;
                        break;
                    default:
                        scan_bus(i2c_summary, sizeof(i2c_summary));
                        snprintf(last_event, sizeof(last_event), "K4 %s", i2c_summary);
                        break;
                    }
                }
            } else if (ev.type == EV_CLAP) {
                claps++;
                snprintf(last_event, sizeof(last_event), "CLAP #%lu", (unsigned long)claps);
                app_log_lock();
                printf("[hwtest] sound trigger #%lu\n", (unsigned long)claps);
                app_log_unlock();
            }
        }

        light_reading_t lr = { 0 };
        if (hw->light) {
            light_read(&lr);
        }
        touch_reading_t tr = { 0 };
        if (hw->touch) {
            touch_poll(&tr);
            if (tr.pressed && !touch_was) {
                touches++;
                snprintf(last_event, sizeof(last_event), "TOUCH #%lu", (unsigned long)touches);
            }
            touch_was = tr.pressed;
        }
        mpu6050_sample_t ms = { 0 };
        if (hw->mpu && mpu6050_read(&ms) == ESP_OK) {
            float mag = sqrtf(ms.ax * ms.ax + ms.ay * ms.ay + ms.az * ms.az);
            float dev = mag > 1.0f ? mag - 1.0f : 1.0f - mag;
            shake_peak = shake_peak * 0.9f;
            if (dev > shake_peak) {
                shake_peak = dev;
            }
        }
        uint8_t btn = buttons_state();
        uint32_t now = app_now_ms();

        if (hw->oled) {
            char line[24];
            gfx_clear();
            gfx_text(UI_MARGIN_X, UI_MARGIN_Y, "HW TEST", 1, GFX_SET);
            gfx_text_right(GFX_W - UI_MARGIN_X, UI_MARGIN_Y, i2c_summary, 1, GFX_SET);
            gfx_hline(UI_MARGIN_X, UI_MARGIN_Y + 8, GFX_W - 2 * UI_MARGIN_X, GFX_SET);
            snprintf(line, sizeof(line), "LIGHT %4dmV r%4d", lr.mv_filtered, lr.raw);
            gfx_text(UI_MARGIN_X, 12, hw->light ? line : "LIGHT --", 1, GFX_SET);
            snprintf(line, sizeof(line), "TOUCH %4lu/%4lu %s", (unsigned long)tr.value, (unsigned long)tr.threshold, tr.pressed ? "P" : "-");
            gfx_text(UI_MARGIN_X, 20, hw->touch ? line : "TOUCH --", 1, GFX_SET);
            snprintf(line, sizeof(line), "ACC %+.2f %+.2f %+.2f", (double)ms.ax, (double)ms.ay, (double)ms.az);
            gfx_text(UI_MARGIN_X, 28, hw->mpu ? line : "MPU --", 1, GFX_SET);
            snprintf(line, sizeof(line), "T%4.1fC SND%d n%lu", (double)(ms.temp_c + TEMP_OFFSET_C), sound_level(), (unsigned long)claps);
            gfx_text(UI_MARGIN_X, 36, line, 1, GFX_SET);
            snprintf(line, sizeof(line), "BTN %c %c %c %c", (btn & 1) ? 'L' : '.', (btn & 2) ? 'R' : '.', (btn & 4) ? 'O' : '.',
                     (btn & 8) ? 'B' : '.');
            gfx_text(UI_MARGIN_X, 44, line, 1, GFX_SET);
            gfx_fill_rect(UI_MARGIN_X, 53, GFX_W - 2 * UI_MARGIN_X, 9, GFX_SET);
            gfx_text(UI_MARGIN_X + 2, 54, last_event, 1, GFX_CLEAR);
            ssd1306_flush();
        }

        if (now - last_print >= HWTEST_PRINT_MS) {
            last_print = now;
            app_log_lock();
            printf("[hwtest] light %4d mV (raw %4d) | touch %5lu base %5lu thr %5lu %s | acc %+.2f %+.2f %+.2f g peak %.2f | temp %.1f C | sound lvl %d n=%lu | btn 0x%X\n",
                   lr.mv_filtered, lr.raw, (unsigned long)tr.value, (unsigned long)tr.baseline, (unsigned long)tr.threshold,
                   tr.pressed ? "PRESSED" : "-", (double)ms.ax, (double)ms.ay, (double)ms.az, (double)shake_peak,
                   (double)(ms.temp_c + TEMP_OFFSET_C), sound_level(), (unsigned long)claps, (unsigned)btn);
            app_log_unlock();
        }
        vTaskDelayUntil(&wake, pdMS_TO_TICKS(HWTEST_PERIOD_MS));
    }
}
