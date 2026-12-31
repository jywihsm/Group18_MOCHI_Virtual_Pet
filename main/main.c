#include <stdarg.h>
#include <stdio.h>
#include <string.h>
#include "app_config.h"
#include "app_shared.h"
#include "drivers/audio_i2s.h"
#include "drivers/buttons.h"
#include "drivers/i2c_bus.h"
#include "drivers/light.h"
#include "drivers/mpu6050.h"
#include "drivers/sound.h"
#include "drivers/ssd1306.h"
#include "drivers/touch.h"
#include "drivers/vibration.h"
#include "esp_chip_info.h"
#include "esp_idf_version.h"
#include "esp_system.h"
#include "freertos/FreeRTOS.h"
#include "freertos/task.h"
#include "hwtest.h"
#include "storage/save.h"
#include "tasks/audio_task.h"
#include "tasks/console_task.h"
#include "tasks/pet_task.h"
#include "tasks/sensor_task.h"
#include "tasks/ui_task.h"
#include "ui/ui_model.h"

#ifndef APP_FORCE_HWTEST
#define APP_FORCE_HWTEST 0
#endif

#define READY_WAIT_MS 3000

static boot_report_t s_boot;
static int s_failures;

static const int BUTTON_PINS[BTN_COUNT] = { PIN_BTN_LEFT, PIN_BTN_RIGHT, PIN_BTN_OK, PIN_BTN_BACK };

static void boot_line(const char *fmt, ...)
{
    if (s_boot.count >= sizeof(s_boot.line) / sizeof(s_boot.line[0])) {
        return;
    }
    va_list ap;
    va_start(ap, fmt);
    vsnprintf(s_boot.line[s_boot.count], sizeof(s_boot.line[0]), fmt, ap);
    va_end(ap);
    s_boot.count++;
}

static bool check(const char *what, esp_err_t err, const char *detail_fmt, ...)
{
    char detail[64] = "";
    if (detail_fmt) {
        va_list ap;
        va_start(ap, detail_fmt);
        vsnprintf(detail, sizeof(detail), detail_fmt, ap);
        va_end(ap);
    }
    if (err == ESP_OK) {
        printf("[init] %-10s %s OK\n", what, detail);
    } else {
        s_failures++;
        printf("[init] %-10s %s FAIL (%s)\n", what, detail, esp_err_to_name(err));
    }
    return err == ESP_OK;
}

static void print_banner(void)
{
    esp_chip_info_t chip;
    esp_chip_info(&chip);
    printf("\n\n==============================================\n");
    printf(" %s virtual pet v%s  (ESP-IDF %s)\n", APP_NAME, APP_VERSION, esp_get_idf_version());
    printf(" chip ESP32 rev %d, %d core(s), reset reason %d\n", chip.revision, chip.cores, (int)esp_reset_reason());
    printf("==============================================\n");
}

void app_main(void)
{
    print_banner();
    hw_status_t hw = { 0 };

    if (app_shared_init() != ESP_OK) {
        printf("[init] FATAL: cannot create queues/mutexes\n");
        return;
    }
    printf("[init] RTOS objects: input queue %d, pet mutex, log mutex, event group OK\n", INPUT_QUEUE_LEN);

    esp_err_t err = save_init();
    check("NVS", err, NULL);
    settings_load();
    printf("[init] settings   volume %u bgm %u vibrate %u lowpower %u speed x%u\n", (unsigned)g_settings.volume, (unsigned)g_settings.bgm,
           (unsigned)g_settings.vibrate, (unsigned)g_settings.lowpower, (unsigned)g_settings.time_scale);

    err = i2c_bus_init(I2C_PORT_NUM, PIN_I2C_SDA, PIN_I2C_SCL, I2C_TIMEOUT_MS, I2C_MUTEX_WAIT_MS);
    bool bus_ok = check("I2C bus", err, "SDA=%d SCL=%d %d kHz", PIN_I2C_SDA, PIN_I2C_SCL, I2C_FREQ_HZ / 1000);
    if (bus_ok) {
        uint8_t found[16];
        int n = i2c_bus_scan(found, 16);
        printf("[init] I2C scan   %d device(s):", n);
        for (int i = 0; i < n && i < 16; i++) {
            printf(" 0x%02X", found[i]);
        }
        printf("\n");
        boot_line("I2C   %d device(s)", n);

        err = ssd1306_init(OLED_I2C_ADDR, I2C_FREQ_HZ, OLED_COLUMN_OFFSET);
        hw.oled = check("SSD1306", err, "addr 0x%02X", OLED_I2C_ADDR);
        boot_line("OLED  %s", hw.oled ? "OK" : "FAIL");

        uint8_t who = 0;
        err = mpu6050_init(MPU_I2C_ADDR, I2C_FREQ_HZ, MPU_ACCEL_FS_G, &who);
        hw.mpu = check("MPU6050", err, "WHO_AM_I = 0x%02X", who);
        boot_line("MPU   0x%02X %s", who, hw.mpu ? "OK" : "FAIL");
    } else {
        boot_line("I2C   FAIL");
    }

    bool cali = false;
    err = light_init(LIGHT_ADC_CHANNEL, LIGHT_EMA_ALPHA, &cali);
    hw.light = check("Light", err, "ADC1_CH%d GPIO%d 12dB cali=%s", LIGHT_ADC_CHANNEL, PIN_LIGHT_AO, cali ? "line" : "none");
    if (hw.light) {
        light_reading_t lr;
        light_read(&lr);
        printf("[init] Light      first reading %d mV (raw %d)\n", lr.mv, lr.raw);
        boot_line("LIGHT %d mV", lr.mv);
    } else {
        boot_line("LIGHT FAIL");
    }

    err = touch_init(TOUCH_CHANNEL, TOUCH_CAL_SAMPLES, TOUCH_ACTIVE_RATIO, TOUCH_RELEASE_RATIO);
    hw.touch = check("Touch", err, "T%d GPIO%d", TOUCH_CHANNEL, PIN_TOUCH);
    if (hw.touch) {
        touch_reading_t tr;
        touch_poll(&tr);
        printf("[init] Touch      baseline %lu threshold %lu\n", (unsigned long)tr.baseline, (unsigned long)tr.threshold);
        boot_line("TOUCH base %lu", (unsigned long)tr.baseline);
    } else {
        boot_line("TOUCH FAIL");
    }

    err = sound_init(PIN_SOUND_DO, SOUND_ACTIVE_LEVEL, SOUND_DEBOUNCE_MS, ui_sound_isr, NULL);
    hw.sound = check("Sound", err, "GPIO%d active level %d", PIN_SOUND_DO, sound_active_level());

    err = vibration_init(PIN_VIBRATION, VIB_LEDC_TIMER, VIB_LEDC_CHANNEL, VIB_PWM_FREQ_HZ, VIB_PWM_BITS, VIB_MIN_DUTY_PCT);
    hw.vibration = check("Vibration", err, "GPIO%d LEDC %d Hz %d bit", PIN_VIBRATION, VIB_PWM_FREQ_HZ, VIB_PWM_BITS);

    err = audio_i2s_init(PIN_I2S_BCLK, PIN_I2S_LRC, PIN_I2S_DIN, AUDIO_SAMPLE_RATE, AUDIO_DMA_DESC_NUM, AUDIO_DMA_FRAME_NUM);
    hw.i2s = check("I2S", err, "BCLK=%d LRC=%d DIN=%d %d Hz", PIN_I2S_BCLK, PIN_I2S_LRC, PIN_I2S_DIN, AUDIO_SAMPLE_RATE);
    boot_line("SND %s AUD %s", hw.sound ? "OK" : "--", hw.i2s ? "OK" : "--");

    buttons_config_t bcfg = {
        .pins = BUTTON_PINS,
        .count = BTN_COUNT,
        .sample_period_us = BTN_SAMPLE_PERIOD_US,
        .stable_samples = BTN_STABLE_SAMPLES,
        .long_press_ms = BTN_LONG_PRESS_MS,
        .idle_stop_samples = BTN_IDLE_STOP_SAMPLES,
        .callback = ui_button_isr,
        .ctx = NULL,
    };
    err = buttons_init(&bcfg);
    hw.buttons = check("Buttons", err, "K1=%d K2=%d K3=%d K4=%d", PIN_BTN_LEFT, PIN_BTN_RIGHT, PIN_BTN_OK, PIN_BTN_BACK);

    printf("[init] %d module(s) failed\n", s_failures);

    vTaskDelay(pdMS_TO_TICKS(50));
    bool hwtest = APP_FORCE_HWTEST || (hw.buttons && buttons_raw_pressed(BTN_BACK));
    if (hwtest) {
        hwtest_run(&hw);
        return;
    }

    err = audio_task_start(hw.i2s);
    check("AudioTask", err, "prio %d core %d", TASK_AUDIO_PRIO, TASK_AUDIO_CORE);
    audio_set_volume(g_settings.volume);

    err = pet_task_start();
    check("PetTask", err, "prio %d timer %d ms", TASK_PET_PRIO, PET_TICK_MS);

    sensor_hw_t shw = {
        .light_ok = hw.light,
        .touch_ok = hw.touch,
        .mpu_ok = hw.mpu,
        .sound_ok = hw.sound,
    };
    err = sensor_task_start(&shw);
    check("SensorTask", err, "prio %d/%d core %d", TASK_SENSOR_PRIO, TASK_MOTION_PRIO, TASK_SENSOR_CORE);

    err = ui_task_start(hw.oled, &s_boot);
    check("UITask", err, "prio %d %d fps", TASK_UI_PRIO, UI_FPS);

    err = console_task_start();
    check("Console", err, "UART0 %d baud", 115200);

    EventBits_t bits = xEventGroupWaitBits(g_app_events, EVT_READY_ALL, pdFALSE, pdTRUE, pdMS_TO_TICKS(READY_WAIT_MS));
    if ((bits & EVT_READY_ALL) == EVT_READY_ALL) {
        printf("[init] all tasks ready (event bits 0x%04lX)\n", (unsigned long)bits);
    } else {
        printf("[init] WARNING: tasks not ready, missing bits 0x%04lX\n", (unsigned long)(EVT_READY_ALL & ~bits));
    }
    printf("[init] free heap %lu bytes. Type HELP for commands. Hold K3+K4 3 s = time x%d, K1+K2 2 s = stats.\n",
           (unsigned long)esp_get_free_heap_size(), TIME_ACCEL_FACTOR);
}
