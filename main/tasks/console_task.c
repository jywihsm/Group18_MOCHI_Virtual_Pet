#include "console_task.h"

#include <ctype.h>
#include <stdarg.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include "app_config.h"
#include "app_shared.h"
#include "audio_task.h"
#include "driver/uart.h"
#include "drivers/buttons.h"
#include "drivers/i2c_bus.h"
#include "drivers/ssd1306.h"
#include "drivers/vibration.h"
#include "esp_heap_caps.h"
#include "esp_rom_sys.h"
#include "esp_system.h"
#include "feedback.h"
#include "freertos/FreeRTOS.h"
#include "freertos/task.h"
#include "pet/sounds.h"
#include "pet_task.h"
#include "sensor_task.h"
#include "storage/save.h"
#include "ui_task.h"

#define CONSOLE_UART     UART_NUM_0
#define CONSOLE_LINE_MAX         96
#define MAX_TOKENS       4
#define MAX_TASKS        24
#define STATS_BUF_SIZE   1536

static const vib_step_t VIB_TEST[] = { { 100, 200 }, { 0, 150 }, { 60, 200 }, { 0, 150 }, { 35, 300 } };

static void lock(void)
{
    app_log_lock();
}

static void unlock(void)
{
    app_log_unlock();
}

static void print_latency(const char *name, const latency_stat_t *s)
{
    uint32_t avg = s->count ? (uint32_t)(s->sum_us / s->count) : 0;
    printf("  %-22s n=%-6lu last=%-6lu avg=%-6lu max=%lu us\n", name, (unsigned long)s->count, (unsigned long)s->last_us,
           (unsigned long)avg, (unsigned long)s->max_us);
}

static const char *state_name(eTaskState st)
{
    switch (st) {
    case eRunning:
        return "RUN";
    case eReady:
        return "READY";
    case eBlocked:
        return "BLOCK";
    case eSuspended:
        return "SUSP";
    case eDeleted:
        return "DEL";
    default:
        return "?";
    }
}

void console_print_stats(void)
{
    char *buf = malloc(STATS_BUF_SIZE);
    TaskStatus_t *tasks = malloc(sizeof(TaskStatus_t) * MAX_TASKS);
    lock();
    printf("\n===== RUNTIME STATS (uptime %lu s) =====\n", (unsigned long)(app_now_ms() / 1000));
    if (buf) {
        buf[0] = 0;
        vTaskGetRunTimeStats(buf);
        printf("Task            Abs time        CPU%%\n%s", buf);
    }
    if (tasks) {
        configRUN_TIME_COUNTER_TYPE total = 0;
        UBaseType_t n = uxTaskGetSystemState(tasks, MAX_TASKS, &total);
        printf("-- stack high water mark (bytes left) --\n");
        for (UBaseType_t i = 0; i < n; i++) {
            printf("  %-12s prio %2u core %2d %-5s free %5u\n", tasks[i].pcTaskName, (unsigned)tasks[i].uxCurrentPriority,
                   tasks[i].xCoreID == tskNO_AFFINITY ? -1 : (int)tasks[i].xCoreID, state_name(tasks[i].eCurrentState),
                   (unsigned)tasks[i].usStackHighWaterMark);
        }
    }
    printf("-- latency (event source -> handler) --\n");
    print_latency("button ISR->queue", &g_lat_button_queue);
    print_latency("clap ISR->queue", &g_lat_clap_queue);
    print_latency("MPU INT->notify", &g_lat_motion_notify);

    buttons_stats_t bs;
    buttons_get_stats(&bs);
    uint32_t mhz = esp_rom_get_cpu_ticks_per_us();
    printf("-- buttons: edge irq %lu, scan irq %lu, scan starts %lu, scan ISR avg %lu cyc (%lu.%02lu us) max %lu cyc\n",
           (unsigned long)bs.edge_irqs, (unsigned long)bs.timer_irqs, (unsigned long)bs.timer_starts, (unsigned long)bs.avg_isr_cycles,
           (unsigned long)(bs.avg_isr_cycles / mhz), (unsigned long)((bs.avg_isr_cycles % mhz) * 100 / mhz), (unsigned long)bs.max_isr_cycles);

    audio_stats_t as;
    audio_get_stats(&as);
    printf("-- audio: chunks %lu, render avg %lu us max %lu us (budget %lu us), dropped cmds %lu, i2s errors %lu, music %s %s\n",
           (unsigned long)as.chunks, (unsigned long)as.avg_render_us, (unsigned long)as.max_render_us,
           (unsigned long)(AUDIO_CHUNK_FRAMES * 1000000UL / AUDIO_SAMPLE_RATE), (unsigned long)as.dropped_cmds,
           (unsigned long)as.write_errors, as.music_on ? music_name(as.music_id) : "-", as.i2s_on ? "(I2S on)" : "(I2S off)");

    i2c_bus_stats_t is;
    i2c_bus_get_stats(&is);
    printf("-- i2c: transfers %lu, errors %lu, mutex timeouts %lu, max mutex wait %lu us\n", (unsigned long)is.transfers,
           (unsigned long)is.errors, (unsigned long)is.lock_timeouts, (unsigned long)is.max_wait_us);

    ssd1306_stats_t os;
    ssd1306_get_stats(&os);
    printf("-- oled: flushes %lu, pages %lu, last %lu us, max %lu us, errors %lu\n", (unsigned long)os.flushes,
           (unsigned long)os.pages_sent, (unsigned long)os.last_flush_us, (unsigned long)os.max_flush_us, (unsigned long)os.errors);

    uint32_t lp_count;
    uint64_t lp_us;
    ui_get_lowpower_stats(&lp_count, &lp_us);
    printf("-- power: light sleeps %lu, slept %llu ms (%.1f%% of uptime)\n", (unsigned long)lp_count,
           (unsigned long long)(lp_us / 1000), app_now_ms() ? (double)(lp_us / 10.0 / app_now_ms()) : 0.0);
    printf("-- heap: free %lu, min free %lu, largest block %lu | NVS writes %lu | pet ticks %lu | queue %u/%u\n",
           (unsigned long)esp_get_free_heap_size(), (unsigned long)esp_get_minimum_free_heap_size(),
           (unsigned long)heap_caps_get_largest_free_block(MALLOC_CAP_8BIT), (unsigned long)save_write_count(),
           (unsigned long)pet_task_tick_count(), (unsigned)uxQueueMessagesWaiting(g_input_event_queue), (unsigned)INPUT_QUEUE_LEN);
    EventBits_t b = xEventGroupGetBits(g_app_events);
    printf("-- event bits 0x%04lX:%s%s%s%s%s%s%s\n", (unsigned long)b, (b & EVT_SLEEPING) ? " SLEEPING" : "", (b & EVT_SICK) ? " SICK" : "",
           (b & EVT_AUDIO_PLAYING) ? " AUDIO" : "", (b & EVT_TIME_ACCEL) ? " TIME_ACCEL" : "", (b & EVT_DEAD) ? " DEAD" : "",
           (b & EVT_LOW_POWER) ? " LOW_POWER" : "", (b & EVT_DARK) ? " DARK" : "");
    printf("========================================\n");
    unlock();
    free(buf);
    free(tasks);
}

void console_print_sensors(void)
{
    sensor_snapshot_t s;
    sensor_get_snapshot(&s);
    lock();
    printf("[sensors] light %s raw %d %d mV ema %d mV %s\n", s.light_ok ? "OK" : "--", s.light_raw, s.light_mv, s.light_mv_filtered,
           s.dark ? "DARK" : "BRIGHT");
    printf("[sensors] touch %s value %lu base %lu thr %lu %s count %lu\n", s.touch_ok ? "OK" : "--", (unsigned long)s.touch_value,
           (unsigned long)s.touch_baseline, (unsigned long)s.touch_threshold, s.touch_pressed ? "PRESSED" : "released",
           (unsigned long)s.touches);
    printf("[sensors] mpu %s acc %.2f %.2f %.2f g temp %.1f C %s %s | shakes %lu irq %lu poll %lu last %.2f g (%s, %u swings)\n",
           s.mpu_ok ? "OK" : "--", (double)s.ax, (double)s.ay, (double)s.az, (double)s.temp_c, s.upside_down ? "UPSIDE-DOWN" : "upright",
           s.climate == 1 ? "COLD" : (s.climate == 2 ? "HOT" : "comfy"), (unsigned long)s.shakes, (unsigned long)s.motion_irqs,
           (unsigned long)s.motion_poll_hits, (double)s.last_shake_g, s.last_shake_hard ? "hard" : "light", (unsigned)s.last_shake_swings);
    printf("[sensors] sound %s active level %u now %d claps %lu | loop %lu ms x%lu | buttons 0x%02X\n", s.sound_ok ? "OK" : "--",
           (unsigned)s.sound_active_level, (int)s.sound_level, (unsigned long)s.claps, (unsigned long)s.period_ms, (unsigned long)s.loops,
           (unsigned)buttons_state());
    unlock();
}

static void print_help(void)
{
    lock();
    printf("Commands (case-insensitive):\n"
           "  HELP | STATUS | STATS | TASKS | SENSORS | SCAN\n"
           "  LOG ON|OFF          periodic status print\n"
           "  SPEED n             time scale 1..%d      FF minutes   fast-forward\n"
           "  FEED | SNACK | CLEAN | BATH | MEDICINE | HOME\n"
           "  SET FULL|MOOD|CLEAN|ENERGY|HEALTH|CARE|POOP|WEIGHT value\n"
           "  SICK | EVOLVE | RESET | SAVE | ERASE\n"
           "  TOUCH | CLAP | SHAKE [HARD] | FLIP | UNFLIP | DARK | BRIGHT   simulate sensors\n"
           "  TEMP celsius | TEMP OFF | TOUCHCAL\n"
           "  VIB | TONE hz ms | SFX n | MUSIC n | STOP | VOL 0..3 | BGM ON|OFF\n"
           "  LOWPOWER ON|OFF\n", TIME_SCALE_MAX);
    unlock();
}

static void print_tasks(void)
{
    char *buf = malloc(STATS_BUF_SIZE);
    if (!buf) {
        return;
    }
    buf[0] = 0;
    vTaskList(buf);
    lock();
    printf("Name          State Prio Stack Num Core\n%s", buf);
    unlock();
    free(buf);
}

static void print_scan(void)
{
    uint8_t found[16];
    int n = i2c_bus_scan(found, 16);
    lock();
    printf("[i2c] scan found %d device(s):", n);
    for (int i = 0; i < n && i < 16; i++) {
        printf(" 0x%02X%s", found[i], found[i] == OLED_I2C_ADDR ? "(OLED)" : (found[i] == MPU_I2C_ADDR ? "(MPU6050)" : ""));
    }
    printf("\n");
    unlock();
}

static void reply(const char *fmt, ...)
{
    va_list ap;
    va_start(ap, fmt);
    lock();
    vprintf(fmt, ap);
    printf("\n");
    unlock();
    va_end(ap);
}

static bool parse_on_off(const char *s, uint8_t *out)
{
    if (!s) {
        return false;
    }
    if (strcmp(s, "ON") == 0 || strcmp(s, "1") == 0) {
        *out = 1;
        return true;
    }
    if (strcmp(s, "OFF") == 0 || strcmp(s, "0") == 0) {
        *out = 0;
        return true;
    }
    return false;
}

static bool parse_long(const char *s, long *out)
{
    if (!s || !*s) {
        return false;
    }
    char *end;
    long v = strtol(s, &end, 10);
    if (*end) {
        return false;
    }
    *out = v;
    return true;
}

static int stat_index(const char *name)
{
    if (strcmp(name, "FULL") == 0 || strcmp(name, "SATIETY") == 0 || strcmp(name, "FOOD") == 0) {
        return STAT_SATIETY;
    }
    if (strcmp(name, "MOOD") == 0) {
        return STAT_MOOD;
    }
    if (strcmp(name, "CLEAN") == 0) {
        return STAT_CLEAN;
    }
    if (strcmp(name, "ENERGY") == 0) {
        return STAT_ENERGY;
    }
    if (strcmp(name, "HEALTH") == 0) {
        return STAT_HEALTH;
    }
    return -1;
}

static void cmd_set(char **tok, int n)
{
    long v;
    if (n < 3 || !parse_long(tok[2], &v)) {
        reply("ERR usage: SET <stat> <value>");
        return;
    }
    int si = stat_index(tok[1]);
    pet_lock();
    pet_t *p = pet_get();
    bool ok = true;
    if (si >= 0) {
        p->stat[si] = (float)(v < 0 ? 0 : (v > 100 ? 100 : v));
    } else if (strcmp(tok[1], "CARE") == 0) {
        p->care = (int32_t)v;
    } else if (strcmp(tok[1], "POOP") == 0) {
        p->poop = (uint8_t)(v < 0 ? 0 : (v > PET_POOP_MAX ? PET_POOP_MAX : v));
    } else if (strcmp(tok[1], "WEIGHT") == 0) {
        p->weight = (uint16_t)(v < 1 ? 1 : (v > 999 ? 999 : v));
    } else {
        ok = false;
    }
    pet_unlock();
    if (ok) {
        reply("OK %s = %ld", tok[1], v);
        pet_task_print_status();
    } else {
        reply("ERR unknown field %s", tok[1]);
    }
}

static void execute(char *line)
{
    char *tok[MAX_TOKENS] = { 0 };
    int n = 0;
    char *save = NULL;
    for (char *t = strtok_r(line, " \t", &save); t && n < MAX_TOKENS; t = strtok_r(NULL, " \t", &save)) {
        tok[n++] = t;
    }
    if (n == 0) {
        return;
    }
    const char *c = tok[0];
    long v = 0;
    uint8_t onoff = 0;

    if (strcmp(c, "HELP") == 0 || strcmp(c, "?") == 0) {
        print_help();
    } else if (strcmp(c, "STATUS") == 0) {
        pet_task_print_status();
    } else if (strcmp(c, "STATS") == 0) {
        console_print_stats();
    } else if (strcmp(c, "TASKS") == 0) {
        print_tasks();
    } else if (strcmp(c, "SENSORS") == 0) {
        console_print_sensors();
    } else if (strcmp(c, "SCAN") == 0) {
        print_scan();
    } else if (strcmp(c, "LOG") == 0) {
        if (parse_on_off(tok[1], &onoff)) {
            g_settings.log = onoff;
            reply("OK periodic log %s", onoff ? "ON" : "OFF");
        } else {
            reply("ERR usage: LOG ON|OFF");
        }
    } else if (strcmp(c, "SPEED") == 0) {
        if (parse_long(tok[1], &v) && v >= 1 && v <= TIME_SCALE_MAX) {
            if (v == TIME_RUSH_SCALE && pet_task_time_scale() != v) {
                feedback(FB_TIME_RUSH);
            } else if (v != TIME_RUSH_SCALE) {
                audio_stop_clip();
            }
            pet_task_set_time_scale((uint16_t)v);
            reply("OK time scale x%ld", v);
        } else {
            reply("ERR usage: SPEED 1..%d", TIME_SCALE_MAX);
        }
    } else if (strcmp(c, "FF") == 0) {
        if (parse_long(tok[1], &v) && v > 0 && v <= 7 * 24 * 60) {
            pet_task_fast_forward((uint32_t)v * 60);
            reply("OK fast-forward %ld min", v);
        } else {
            reply("ERR usage: FF minutes");
        }
    } else if (strcmp(c, "FEED") == 0 || strcmp(c, "MEAL") == 0) {
        app_post_event(EV_REMOTE, REMOTE_FEED, 0);
    } else if (strcmp(c, "SNACK") == 0) {
        app_post_event(EV_REMOTE, REMOTE_SNACK, 0);
    } else if (strcmp(c, "CLEAN") == 0) {
        app_post_event(EV_REMOTE, REMOTE_CLEAN, 0);
    } else if (strcmp(c, "BATH") == 0) {
        app_post_event(EV_REMOTE, REMOTE_BATH, 0);
    } else if (strcmp(c, "MEDICINE") == 0 || strcmp(c, "MED") == 0) {
        app_post_event(EV_REMOTE, REMOTE_MEDICINE, 0);
    } else if (strcmp(c, "HOME") == 0) {
        app_post_event(EV_REMOTE, REMOTE_HOME, 0);
    } else if (strcmp(c, "SET") == 0) {
        cmd_set(tok, n);
    } else if (strcmp(c, "SICK") == 0) {
        pet_lock();
        pet_force_sick(pet_get());
        pet_unlock();
        reply("OK pet is sick now");
    } else if (strcmp(c, "EVOLVE") == 0) {
        pet_lock();
        pet_force_evolve(pet_get());
        pet_unlock();
        pet_task_fast_forward(1);
        reply("OK evolving");
    } else if (strcmp(c, "RESET") == 0) {
        app_post_event(EV_REMOTE, REMOTE_RESET, 0);
    } else if (strcmp(c, "SAVE") == 0) {
        esp_err_t err = pet_task_save_now();
        settings_save();
        reply("%s save (writes %lu)", err == ESP_OK ? "OK" : esp_err_to_name(err), (unsigned long)save_write_count());
    } else if (strcmp(c, "ERASE") == 0) {
        esp_err_t err = pet_task_erase_save();
        reply("%s erase pet save (reboot to start fresh)", err == ESP_OK ? "OK" : esp_err_to_name(err));
    } else if (strcmp(c, "TOUCH") == 0) {
        app_post_event(EV_TOUCH, 0, 0);
    } else if (strcmp(c, "CLAP") == 0) {
        app_post_event(EV_CLAP, 1, 0);
    } else if (strcmp(c, "SHAKE") == 0) {
        bool hard = tok[1] && strcmp(tok[1], "HARD") == 0;
        app_post_event(EV_SHAKE, hard ? 1 : 0, hard ? 2000 : 700);
    } else if (strcmp(c, "FLIP") == 0) {
        app_post_event(EV_FLIP, 1, 0);
    } else if (strcmp(c, "UNFLIP") == 0) {
        app_post_event(EV_FLIP, 0, 0);
    } else if (strcmp(c, "DARK") == 0) {
        app_post_event(EV_LIGHT, 1, 0);
    } else if (strcmp(c, "BRIGHT") == 0) {
        app_post_event(EV_LIGHT, 0, 0);
    } else if (strcmp(c, "TEMP") == 0) {
        if (tok[1] && strcmp(tok[1], "OFF") == 0) {
            sensor_override_temperature(false, 0);
            reply("OK temperature from MPU6050");
        } else if (parse_long(tok[1], &v) && v > -40 && v < 85) {
            sensor_override_temperature(true, (float)v);
            reply("OK temperature override %ld C", v);
        } else {
            reply("ERR usage: TEMP celsius | TEMP OFF");
        }
    } else if (strcmp(c, "TOUCHCAL") == 0) {
        sensor_request_touch_calibration();
        reply("OK touch recalibration requested (do not touch)");
    } else if (strcmp(c, "VIB") == 0) {
        vibration_play(VIB_TEST, sizeof(VIB_TEST) / sizeof(VIB_TEST[0]));
        reply("OK vibration test pattern");
    } else if (strcmp(c, "TONE") == 0) {
        long ms = 300;
        if (parse_long(tok[1], &v) && v >= 20 && v <= 8000) {
            if (tok[2]) {
                parse_long(tok[2], &ms);
            }
            audio_tone((uint16_t)v, (uint16_t)(ms < 10 ? 10 : (ms > 5000 ? 5000 : ms)));
            reply("OK tone %ld Hz %ld ms", v, ms);
        } else {
            reply("ERR usage: TONE hz [ms]");
        }
    } else if (strcmp(c, "SFX") == 0) {
        if (parse_long(tok[1], &v) && v >= 0 && v < SFX_COUNT) {
            audio_play_sfx((int)v);
            reply("OK sfx %s", sfx_name((int)v));
        } else {
            lock();
            printf("SFX ids:");
            for (int i = 0; i < SFX_COUNT; i++) {
                printf(" %d=%s", i, sfx_name(i));
            }
            printf("\n");
            unlock();
        }
    } else if (strcmp(c, "MUSIC") == 0) {
        if (parse_long(tok[1], &v) && v >= 0 && v < MUSIC_COUNT) {
            audio_play_music((int)v);
            reply("OK music %s", music_name((int)v));
        } else {
            lock();
            printf("MUSIC ids:");
            for (int i = 0; i < MUSIC_COUNT; i++) {
                printf(" %d=%s", i, music_name(i));
            }
            printf("\n");
            unlock();
        }
    } else if (strcmp(c, "STOP") == 0) {
        audio_stop();
        vibration_stop();
        reply("OK audio/vibration stopped");
    } else if (strcmp(c, "VOL") == 0) {
        if (parse_long(tok[1], &v) && v >= 0 && v <= 3) {
            g_settings.volume = (uint8_t)v;
            audio_set_volume((uint8_t)v);
            settings_save();
            reply("OK volume %ld", v);
        } else {
            reply("ERR usage: VOL 0..3");
        }
    } else if (strcmp(c, "BGM") == 0) {
        if (parse_on_off(tok[1], &onoff)) {
            g_settings.bgm = onoff;
            settings_save();
            reply("OK background music %s", onoff ? "ON" : "OFF");
        } else {
            reply("ERR usage: BGM ON|OFF");
        }
    } else if (strcmp(c, "LOWPOWER") == 0) {
        if (parse_on_off(tok[1], &onoff)) {
            g_settings.lowpower = onoff;
            settings_save();
            reply("OK low power %s", onoff ? "ON" : "OFF");
        } else {
            reply("ERR usage: LOWPOWER ON|OFF");
        }
    } else {
        reply("ERR unknown command '%s' (type HELP)", c);
    }
}

static void console_task(void *arg)
{
    (void)arg;
    char line[CONSOLE_LINE_MAX + 1];
    size_t len = 0;
    bool overflow = false;
    uint8_t rx[32];
    xEventGroupSetBits(g_app_events, EVT_READY_CONSOLE);
    for (;;) {
        int n = uart_read_bytes(CONSOLE_UART, rx, sizeof(rx), pdMS_TO_TICKS(100));
        for (int i = 0; i < n; i++) {
            char ch = (char)rx[i];
            if (ch == '\r' || ch == '\n') {
                if (overflow) {
                    reply("ERR line too long (max %d chars)", CONSOLE_LINE_MAX);
                } else if (len > 0) {
                    line[len] = 0;
                    size_t start = 0;
                    while (line[start] == ' ' || line[start] == '\t') {
                        start++;
                    }
                    size_t end = len;
                    while (end > start && (line[end - 1] == ' ' || line[end - 1] == '\t')) {
                        line[--end] = 0;
                    }
                    if (end > start) {
                        reply("> %s", line + start);
                        execute(line + start);
                    }
                }
                len = 0;
                overflow = false;
            } else if (ch == '\b' || ch == 0x7F) {
                if (len > 0) {
                    len--;
                }
            } else if (isprint((unsigned char)ch)) {
                if (len < CONSOLE_LINE_MAX) {
                    line[len++] = (char)toupper((unsigned char)ch);
                } else {
                    overflow = true;
                }
            }
        }
    }
}

esp_err_t console_task_start(void)
{
    if (!uart_is_driver_installed(CONSOLE_UART)) {
        esp_err_t err = uart_driver_install(CONSOLE_UART, 512, 0, 0, NULL, 0);
        if (err != ESP_OK) {
            return err;
        }
    }
    if (xTaskCreatePinnedToCore(console_task, "console", TASK_CONSOLE_STACK, NULL, TASK_CONSOLE_PRIO, NULL, TASK_CONSOLE_CORE) != pdPASS) {
        return ESP_ERR_NO_MEM;
    }
    return ESP_OK;
}
