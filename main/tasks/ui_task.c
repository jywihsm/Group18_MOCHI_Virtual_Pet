#include "ui_task.h"

#include <stdarg.h>
#include <stdio.h>
#include <string.h>
#include "app_config.h"
#include "app_shared.h"
#include "audio_task.h"
#include "console_task.h"
#include "driver/uart.h"
#include "driver/uart_wakeup.h"
#include "drivers/i2c_bus.h"
#include "drivers/oled_gfx.h"
#include "drivers/ssd1306.h"
#include "drivers/vibration.h"
#include "esp_random.h"
#include "esp_sleep.h"
#include "esp_timer.h"
#include "feedback.h"
#include "freertos/FreeRTOS.h"
#include "freertos/task.h"
#include "pet/sounds.h"
#include "pet_task.h"
#include "sensor_task.h"
#include "storage/save.h"
#include "ui/ui_render.h"

#define BTN_BIT(i)        ((uint8_t)(1u << (i)))
#define COMBO_ACCEL_MASK  (BTN_BIT(BTN_OK) | BTN_BIT(BTN_BACK))
#define COMBO_STATS_MASK  (BTN_BIT(BTN_LEFT) | BTN_BIT(BTN_RIGHT))
#define DEBOUNCE_COMP_US  (BTN_STABLE_SAMPLES * BTN_SAMPLE_PERIOD_US - BTN_SAMPLE_PERIOD_US / 2)

#define RUN_BEST_KEY      "run_best"
#define RUN_BEST_VERSION  1
#define RUN_MAX_DT_MS     200

typedef enum {
    COMBO_NONE = 0,
    COMBO_ACCEL,
    COMBO_STATS,
} combo_t;

static const uint16_t SPEEDS[] = UI_SPEED_STEPS;

static ui_model_t s_m;
static bool s_display_ok;
static bool s_display_on = true;
static bool s_dim;
static uint8_t s_mask;
static uint8_t s_suppress;
static combo_t s_combo;
static uint32_t s_combo_start_ms;
static bool s_combo_fired;
static uint32_t s_last_input_ms;
static bool s_bgm_on;
static bool s_death_loop_on;
static bool s_lp_active;
static bool s_was_asleep;
static uint32_t s_lp_window_until_ms;
static uint32_t s_wake_swallow_until_ms;
static volatile uint32_t s_lp_count;
static volatile uint64_t s_lp_total_us;
static uint32_t s_clap_ignored;
static bool s_go_stamp_pending;
static bool s_settings_dirty;
static uint32_t s_boot_until_ms;
static bool s_uart_wake_ok;
static uint32_t s_api_errors;
static uint32_t s_run_best_ms;
static uint32_t s_run_last_ms;

static void ui_log(const char *fmt, ...)
{
    va_list ap;
    va_start(ap, fmt);
    app_log_lock();
    vprintf(fmt, ap);
    app_log_unlock();
    va_end(ap);
}

static bool api_ok(esp_err_t err, const char *what)
{
    if (err == ESP_OK) {
        return true;
    }
    s_api_errors++;
    if (s_api_errors <= 20 || (s_api_errors % 100) == 0) {
        ui_log("[ui] %s failed: %s (errors %lu)\n", what, esp_err_to_name(err), (unsigned long)s_api_errors);
    }
    return false;
}

static uint32_t rnd(uint32_t n)
{
    return n ? esp_random() % n : 0;
}

bool ui_button_isr(uint8_t index, button_action_t action, uint32_t held_ms, void *ctx)
{
    (void)ctx;
    int16_t held = held_ms > 32767 ? 32767 : (int16_t)held_ms;
    return app_post_event_from_isr(EV_BUTTON, (uint8_t)(((uint8_t)action << 4) | (index & 0x0F)), held);
}

bool ui_sound_isr(void *ctx)
{
    (void)ctx;
    return app_post_event_from_isr(EV_CLAP, 0, 0);
}

void ui_get_lowpower_stats(uint32_t *count, uint64_t *total_us)
{
    *count = s_lp_count;
    *total_us = s_lp_total_us;
}

static void toast(const char *fmt, ...)
{
    va_list ap;
    va_start(ap, fmt);
    vsnprintf(s_m.toast, sizeof(s_m.toast), fmt, ap);
    va_end(ap);
    s_m.toast_until_ms = app_now_ms() + UI_TOAST_MS;
}

static bool anim_running(void)
{
    return s_m.anim != ANIM_NONE && app_now_ms() - s_m.anim_start_ms < s_m.anim_dur_ms;
}

static bool anim_major(anim_t a)
{
    return a == ANIM_HATCH || a == ANIM_EVOLVE || a == ANIM_DIE;
}

static void start_anim_from(anim_t a, uint32_t dur, uint8_t from_stage, uint8_t from_form)
{
    if (anim_running() && anim_major(s_m.anim) && !anim_major(a)) {
        return;
    }
    s_m.anim = a;
    s_m.anim_start_ms = app_now_ms();
    s_m.anim_dur_ms = dur;
    s_m.anim_from_stage = from_stage;
    s_m.anim_from_form = from_form;
}

static void start_anim(anim_t a, uint32_t dur)
{
    start_anim_from(a, dur, s_m.pet.stage, s_m.pet.form);
}

static bool is_game_screen(screen_t s)
{
    return s == SCR_GAME_SELECT || s == SCR_GAME_GUESS || s == SCR_GAME_REACT || s == SCR_GAME_RUN;
}

static void go(screen_t s)
{
    /* 離開小遊戲時，停掉還沒播完的進場音檔 */
    if (is_game_screen(s_m.screen) && !is_game_screen(s)) {
        audio_stop_clip();
    }
    s_m.screen = s;
}

static void refresh_pet(void)
{
    pet_snapshot(&s_m.pet);
}

static void report_result(pet_result_t r)
{
    switch (r) {
    case PET_UNAVAILABLE:
        if (s_m.pet.stage == PET_STAGE_DEAD) {
            toast("...");
        } else {
            toast("Still an egg!");
        }
        break;
    case PET_ASLEEP:
        toast("Shh... sleeping");
        break;
    case PET_REFUSED:
        toast("No thanks!");
        break;
    case PET_NOT_NEEDED:
        toast("Not needed now");
        break;
    case PET_TREATING:
        toast("Needs rest first");
        break;
    case PET_TIRED:
        toast("Too tired...");
        break;
    case PET_MOODY:
        toast("Not in the mood");
        break;
    default:
        toast("%s", pet_result_name(r));
        break;
    }
    feedback(FB_DENY);
}

static void do_meal(void)
{
    pet_lock();
    pet_result_t r = pet_feed_meal(pet_get());
    pet_unlock();
    refresh_pet();
    ui_log("[ui] feed meal -> %s\n", pet_result_name(r));
    if (r == PET_OK) {
        go(SCR_HOME);
        start_anim(ANIM_EAT_MEAL, 2400);
        feedback(FB_EAT);
        toast("Yum! FULL+");
    } else if (r == PET_REFUSED) {
        go(SCR_HOME);
        start_anim(ANIM_REFUSE, 1200);
        feedback(FB_DENY);
        toast("I'm full!");
    } else {
        report_result(r);
    }
}

static void do_snack(void)
{
    pet_lock();
    pet_t *p = pet_get();
    pet_result_t r = pet_feed_snack(p);
    uint8_t recent = p->snack_recent;
    pet_unlock();
    refresh_pet();
    ui_log("[ui] feed snack -> %s (recent %u)\n", pet_result_name(r), (unsigned)recent);
    if (r == PET_OK) {
        go(SCR_HOME);
        start_anim(ANIM_EAT_SNACK, 2400);
        feedback(FB_EAT);
        if (recent > PET_SNACK_LIMIT) {
            toast("Too much candy!");
        } else {
            toast("Sweet! MOOD+");
        }
    } else if (r == PET_REFUSED) {
        go(SCR_HOME);
        start_anim(ANIM_REFUSE, 1200);
        feedback(FB_DENY);
        toast("Can't eat more");
    } else {
        report_result(r);
    }
}

static void do_clean(void)
{
    pet_lock();
    pet_result_t r = pet_clean_poop(pet_get());
    pet_unlock();
    refresh_pet();
    ui_log("[ui] clean -> %s\n", pet_result_name(r));
    if (r == PET_OK) {
        go(SCR_HOME);
        start_anim(ANIM_CLEAN, 1800);
        feedback(FB_CLEAN);
        toast("All clean!");
    } else if (r == PET_NOT_NEEDED) {
        toast("No poop here");
        feedback(FB_DENY);
    } else {
        report_result(r);
    }
}

static void do_bath(void)
{
    pet_lock();
    pet_result_t r = pet_bath(pet_get());
    pet_unlock();
    refresh_pet();
    ui_log("[ui] bath -> %s\n", pet_result_name(r));
    if (r == PET_OK) {
        go(SCR_HOME);
        start_anim(ANIM_BATH, 2000);
        feedback(FB_BATH);
        toast("Squeaky clean!");
    } else if (r == PET_NOT_NEEDED) {
        toast("Already clean");
        feedback(FB_DENY);
    } else {
        report_result(r);
    }
}

static void do_medicine(void)
{
    pet_lock();
    pet_result_t r = pet_give_medicine(pet_get());
    pet_unlock();
    refresh_pet();
    ui_log("[ui] medicine -> %s\n", pet_result_name(r));
    if (r == PET_OK) {
        go(SCR_HOME);
        start_anim(ANIM_MEDICINE, 2000);
        feedback(FB_MEDICINE);
        toast("Get well soon");
    } else if (r == PET_NOT_NEEDED) {
        go(SCR_HOME);
        start_anim(ANIM_REFUSE, 1200);
        feedback(FB_DENY);
        toast("Not sick! MOOD-");
    } else {
        report_result(r);
    }
}

static void do_lights(void)
{
    pet_lock();
    pet_t *p = pet_get();
    pet_result_t r = pet_lights(p, !p->asleep);
    pet_unlock();
    refresh_pet();
    ui_log("[ui] light switch -> %s\n", pet_result_name(r));
    switch (r) {
    case PET_FELL_ASLEEP:
        go(SCR_HOME);
        start_anim(ANIM_YAWN, 1500);
        feedback(FB_YAWN);
        toast("Lights off. Zzz");
        pet_task_request_save();
        break;
    case PET_WOKE_UP:
        go(SCR_HOME);
        start_anim(ANIM_WAKE, 1000);
        feedback(FB_OK);
        toast("Lights on!");
        break;
    case PET_TIRED:
        toast("Still sleepy...");
        feedback(FB_DENY);
        break;
    default:
        report_result(r);
        break;
    }
}

static void do_reset(void)
{
    pet_task_reset();
    go(SCR_HOME);
    s_m.anim = ANIM_NONE;
    toast("A new egg arrives!");
    feedback(FB_OK);
    ui_log("[ui] new egg requested\n");
}

static void toggle_time_accel(void)
{
    uint16_t ns = pet_task_time_scale() > 1 ? 1 : TIME_ACCEL_FACTOR;
    pet_task_set_time_scale(ns);
    audio_stop_clip();
    settings_save();
    toast("TIME x%u", (unsigned)ns);
    feedback(FB_OK);
    ui_log("[ui] time scale -> x%u\n", (unsigned)ns);
}

static void game_reset_state(void)
{
    memset(&s_m.game, 0, sizeof(s_m.game));
    s_m.game.phase_start_ms = app_now_ms();
}

static void game_finish(bool won)
{
    game_state_t *g = &s_m.game;
    g->won = won;
    g->phase = GAME_PHASE_END;
    g->phase_start_ms = app_now_ms();
    pet_lock();
    pet_game_result(pet_get(), won);
    pet_unlock();
    feedback(won ? FB_WIN : FB_LOSE);
    if (s_m.screen == SCR_GAME_GUESS) {
        ui_log("[game] guess finished: %u/%u -> %s\n", (unsigned)g->wins, (unsigned)GAME_GUESS_ROUNDS, won ? "WIN" : "LOSE");
    } else if (s_m.screen == SCR_GAME_RUN) {
        ui_log("[game] run finished: %lu ms best %lu ms%s -> %s\n", (unsigned long)g->run.elapsed_ms, (unsigned long)g->best_ms,
               g->new_best ? " (new)" : "", won ? "WIN" : "LOSE");
    } else {
        ui_log("[game] reaction finished: avg %lu ms best %lu ms fouls %u -> %s\n",
               (unsigned long)(g->total_ms / GAME_REACT_ROUNDS), (unsigned long)g->best_ms, (unsigned)g->fouls, won ? "WIN" : "LOSE");
    }
}

static void game_leave(void)
{
    bool won = s_m.game.won;
    go(SCR_HOME);
    start_anim(won ? ANIM_HAPPY : ANIM_SAD, 2000);
    toast(won ? "Fun! MOOD+" : "Aww... next time");
}

static void game_abort(void)
{
    go(SCR_MENU);
    feedback(FB_BACK);
    ui_log("[game] aborted\n");
}

static void guess_start(void)
{
    game_reset_state();
    s_m.game.phase = GAME_PHASE_ASK;
    go(SCR_GAME_GUESS);
    feedback(FB_OK);
}

static void guess_pick(uint8_t dir)
{
    game_state_t *g = &s_m.game;
    g->choice = dir;
    g->answer = (uint8_t)rnd(2);
    g->last_ok = g->choice == g->answer;
    if (g->last_ok) {
        g->wins++;
    }
    g->phase = GAME_PHASE_SHOW;
    g->phase_start_ms = app_now_ms();
    feedback(g->last_ok ? FB_RIGHT : FB_WRONG);
}

static void react_arm(void)
{
    game_state_t *g = &s_m.game;
    uint32_t now = app_now_ms();
    g->phase = GAME_PHASE_WAIT;
    g->phase_start_ms = now;
    g->go_at_ms = now + GAME_REACT_MIN_WAIT_MS + rnd(GAME_REACT_MAX_WAIT_MS - GAME_REACT_MIN_WAIT_MS);
    g->go_shown_us = 0;
    s_go_stamp_pending = false;
}

static void react_start(void)
{
    game_reset_state();
    react_arm();
    go(SCR_GAME_REACT);
    feedback(FB_OK);
}

static void react_show(void)
{
    s_m.game.phase = GAME_PHASE_SHOW;
    s_m.game.phase_start_ms = app_now_ms();
}

static void react_press(uint32_t stamp_us)
{
    game_state_t *g = &s_m.game;
    int32_t dt = (int32_t)(stamp_us - (uint32_t)DEBOUNCE_COMP_US - g->go_shown_us);
    bool early = g->phase == GAME_PHASE_GO && (g->go_shown_us == 0 || dt < GAME_REACT_MIN_HUMAN_US);
    if (g->phase == GAME_PHASE_WAIT || early) {
        g->last_ok = 0;
        g->fouls++;
        g->total_ms += GAME_REACT_TIMEOUT_MS;
        react_show();
        feedback(FB_WRONG);
        ui_log("[game] reaction round %u: foul\n", (unsigned)(g->round + 1));
        return;
    }
    if (g->phase != GAME_PHASE_GO) {
        return;
    }
    uint32_t ms = (uint32_t)dt / 1000;
    g->last_ms = ms;
    g->last_ok = 1;
    g->total_ms += ms;
    if (g->best_ms == 0 || ms < g->best_ms) {
        g->best_ms = ms;
    }
    react_show();
    feedback(ms <= GAME_REACT_WIN_MS ? FB_RIGHT : FB_OK);
    ui_log("[game] reaction round %u: %lu ms\n", (unsigned)(g->round + 1), (unsigned long)ms);
}

static void run_start(void)
{
    game_reset_state();
    s_m.game.phase = GAME_PHASE_ASK;
    s_m.game.best_ms = s_run_best_ms;
    run_game_init(&s_m.game.run, esp_random());
    go(SCR_GAME_RUN);
    feedback(FB_OK);
}

/* 按下 K3 的瞬間（BUTTON_DOWN）就處理，不等放開 */
static void run_press(void)
{
    game_state_t *g = &s_m.game;
    if (g->phase == GAME_PHASE_ASK) {
        g->phase = GAME_PHASE_GO;
        g->phase_start_ms = s_run_last_ms = app_now_ms();
        feedback(FB_GO);
    } else if (g->phase == GAME_PHASE_GO) {
        run_game_press(&g->run);
    }
}

static void run_finish(void)
{
    game_state_t *g = &s_m.game;
    if (g->run.elapsed_ms > s_run_best_ms) {
        s_run_best_ms = g->run.elapsed_ms;
        g->best_ms = s_run_best_ms;
        g->new_best = 1;
        api_ok(save_write_blob(RUN_BEST_KEY, RUN_BEST_VERSION, &s_run_best_ms, sizeof(s_run_best_ms)), "save run best");
    }
    game_finish(g->run.elapsed_ms >= GAME_RUN_GOAL_MS);
}

static void run_tick(uint32_t now)
{
    game_state_t *g = &s_m.game;
    uint32_t in_phase = now - g->phase_start_ms;
    if (g->phase == GAME_PHASE_GO) {
        uint32_t dt = now - s_run_last_ms;
        s_run_last_ms = now;
        uint32_t ev = run_game_update(&g->run, dt > RUN_MAX_DT_MS ? RUN_MAX_DT_MS : dt, (s_mask & BTN_BIT(BTN_OK)) != 0);
        if (ev & RUN_EV_CRASH) {
            g->phase = GAME_PHASE_SHOW;
            g->phase_start_ms = now;
            feedback(FB_CRASH);
        } else if (ev & RUN_EV_GOAL) {
            feedback(FB_RIGHT);
        } else if (ev & RUN_EV_JUMP) {
            feedback(FB_PLAY);
        }
    } else if (g->phase == GAME_PHASE_SHOW && in_phase >= GAME_RUN_CRASH_MS) {
        run_finish();
    } else if (g->phase == GAME_PHASE_END && in_phase >= GAME_END_SCREEN_MS) {
        game_leave();
    }
}

static void game_tick(uint32_t now)
{
    game_state_t *g = &s_m.game;
    uint32_t in_phase = now - g->phase_start_ms;
    if (s_m.screen == SCR_GAME_GUESS) {
        if (g->phase == GAME_PHASE_SHOW && in_phase >= GAME_GUESS_SHOW_MS) {
            g->round++;
            if (g->round >= GAME_GUESS_ROUNDS) {
                game_finish(g->wins >= GAME_GUESS_WIN);
            } else {
                g->phase = GAME_PHASE_ASK;
                g->phase_start_ms = now;
            }
        } else if (g->phase == GAME_PHASE_END && in_phase >= GAME_END_SCREEN_MS) {
            game_leave();
        }
    } else if (s_m.screen == SCR_GAME_RUN) {
        run_tick(now);
    } else if (s_m.screen == SCR_GAME_REACT) {
        switch (g->phase) {
        case GAME_PHASE_WAIT:
            if ((int32_t)(now - g->go_at_ms) >= 0) {
                g->phase = GAME_PHASE_GO;
                g->phase_start_ms = now;
                g->go_shown_us = 0;
                s_go_stamp_pending = true;
                feedback(FB_GO);
            }
            break;
        case GAME_PHASE_GO:
            if (g->go_shown_us && in_phase >= GAME_REACT_TIMEOUT_MS) {
                g->last_ok = 1;
                g->last_ms = GAME_REACT_TIMEOUT_MS;
                g->total_ms += GAME_REACT_TIMEOUT_MS;
                react_show();
                feedback(FB_WRONG);
            }
            break;
        case GAME_PHASE_SHOW:
            if (in_phase >= GAME_REACT_SHOW_MS) {
                g->round++;
                if (g->round >= GAME_REACT_ROUNDS) {
                    game_finish(g->total_ms / GAME_REACT_ROUNDS <= GAME_REACT_WIN_MS);
                } else {
                    react_arm();
                }
            }
            break;
        case GAME_PHASE_END:
            if (in_phase >= GAME_END_SCREEN_MS) {
                game_leave();
            }
            break;
        default:
            break;
        }
    }
}

static void menu_activate(void)
{
    pet_result_t r;
    switch (s_m.menu_index) {
    case MENU_FEED:
        if (!pet_is_hatched(&s_m.pet)) {
            report_result(PET_UNAVAILABLE);
            return;
        }
        s_m.sub_index = 0;
        go(SCR_FEED);
        feedback(FB_OK);
        break;
    case MENU_CLEAN:
        do_clean();
        break;
    case MENU_BATH:
        do_bath();
        break;
    case MENU_DOCTOR:
        do_medicine();
        break;
    case MENU_GAME:
        pet_lock();
        r = pet_can_play(pet_get());
        pet_unlock();
        if (r != PET_OK) {
            report_result(r);
            return;
        }
        s_m.sub_index = 0;
        go(SCR_GAME_SELECT);
        feedback(FB_GAME_ENTER);
        break;
    case MENU_STATUS:
        s_m.status_page = 0;
        go(SCR_STATUS);
        feedback(FB_OK);
        break;
    case MENU_LIGHT:
        do_lights();
        break;
    case MENU_SETTINGS:
        s_m.settings_index = 0;
        go(SCR_SETTINGS);
        feedback(FB_OK);
        break;
    default:
        break;
    }
}

static void settings_change(void)
{
    switch (s_m.settings_index) {
    case SET_VOLUME:
        g_settings.volume = (uint8_t)((g_settings.volume + 1) % 4);
        audio_set_volume(g_settings.volume);
        feedback(FB_CURSOR);
        break;
    case SET_BGM:
        g_settings.bgm = !g_settings.bgm;
        feedback(FB_OK);
        break;
    case SET_VIBRATE:
        g_settings.vibrate = !g_settings.vibrate;
        feedback(FB_OK);
        break;
    case SET_SPEED: {
        uint16_t cur = pet_task_time_scale();
        size_t n = sizeof(SPEEDS) / sizeof(SPEEDS[0]);
        size_t next = 0;
        for (size_t i = 0; i < n; i++) {
            if (SPEEDS[i] == cur) {
                next = (i + 1) % n;
                break;
            }
        }
        pet_task_set_time_scale(SPEEDS[next]);
        if (SPEEDS[next] != TIME_RUSH_SCALE) {
            audio_stop_clip();
        }
        feedback(SPEEDS[next] == TIME_RUSH_SCALE ? FB_TIME_RUSH : FB_OK);
        ui_log("[ui] time scale -> x%u\n", (unsigned)SPEEDS[next]);
        break;
    }
    case SET_LOWPOWER:
        g_settings.lowpower = !g_settings.lowpower;
        feedback(FB_OK);
        break;
    case SET_NEW_EGG:
        go(SCR_CONFIRM_RESET);
        feedback(FB_OK);
        return;
    default:
        return;
    }
    s_settings_dirty = true;
}

static void settings_leave(screen_t to)
{
    if (s_settings_dirty) {
        s_settings_dirty = false;
        settings_save();
        ui_log("[ui] settings saved: vol %u bgm %u vib %u lowpower %u speed x%u\n", (unsigned)g_settings.volume,
               (unsigned)g_settings.bgm, (unsigned)g_settings.vibrate, (unsigned)g_settings.lowpower, (unsigned)g_settings.time_scale);
    }
    go(to);
}

static void home_summary(void)
{
    const pet_t *p = &s_m.pet;
    if (!pet_is_hatched(p)) {
        toast(p->stage == PET_STAGE_EGG ? "Warm the egg..." : "R.I.P.");
        return;
    }
    toast("F%d M%d C%d E%d H%d", pet_stat_int(p, STAT_SATIETY), pet_stat_int(p, STAT_MOOD), pet_stat_int(p, STAT_CLEAN),
          pet_stat_int(p, STAT_ENERGY), pet_stat_int(p, STAT_HEALTH));
}

static uint8_t wrap(int v, int n)
{
    return (uint8_t)((v % n + n) % n);
}

static void on_key(uint8_t k, bool is_long)
{
    if (is_long) {
        if (k == BTN_BACK && s_m.screen != SCR_HOME) {
            if (s_m.screen == SCR_SETTINGS) {
                settings_leave(SCR_HOME);
            } else {
                go(SCR_HOME);
            }
            feedback(FB_BACK);
        }
        return;
    }
    switch (s_m.screen) {
    case SCR_BOOT:
        go(SCR_HOME);
        break;
    case SCR_HOME:
        if (s_m.pet.stage == PET_STAGE_DEAD && k == BTN_OK) {
            do_reset();
        } else if (k == BTN_BACK) {
            home_summary();
            feedback(FB_CURSOR);
        } else {
            if (k == BTN_LEFT) {
                s_m.menu_index = wrap(s_m.menu_index - 1, MENU_COUNT);
            } else if (k == BTN_RIGHT) {
                s_m.menu_index = wrap(s_m.menu_index + 1, MENU_COUNT);
            }
            go(SCR_MENU);
            feedback(FB_OK);
        }
        break;
    case SCR_MENU:
        if (k == BTN_LEFT || k == BTN_RIGHT) {
            s_m.menu_index = wrap(s_m.menu_index + (k == BTN_LEFT ? -1 : 1), MENU_COUNT);
            feedback(FB_CURSOR);
        } else if (k == BTN_OK) {
            menu_activate();
        } else {
            go(SCR_HOME);
            feedback(FB_BACK);
        }
        break;
    case SCR_FEED:
        if (k == BTN_LEFT || k == BTN_RIGHT) {
            s_m.sub_index ^= 1;
            feedback(FB_CURSOR);
        } else if (k == BTN_OK) {
            if (s_m.sub_index == 0) {
                do_meal();
            } else {
                do_snack();
            }
        } else {
            go(SCR_MENU);
            feedback(FB_BACK);
        }
        break;
    case SCR_GAME_SELECT:
        if (k == BTN_LEFT || k == BTN_RIGHT) {
            s_m.sub_index = wrap(s_m.sub_index + (k == BTN_LEFT ? -1 : 1), GAME_COUNT);
            feedback(FB_CURSOR);
        } else if (k == BTN_OK) {
            pet_lock();
            pet_result_t r = pet_can_play(pet_get());
            pet_unlock();
            if (r != PET_OK) {
                report_result(r);
            } else if (s_m.sub_index == GAME_GUESS) {
                guess_start();
            } else if (s_m.sub_index == GAME_RUN) {
                run_start();
            } else {
                react_start();
            }
        } else {
            go(SCR_MENU);
            feedback(FB_BACK);
        }
        break;
    case SCR_GAME_GUESS:
        if (s_m.game.phase == GAME_PHASE_ASK && (k == BTN_LEFT || k == BTN_RIGHT)) {
            guess_pick(k == BTN_RIGHT ? 1 : 0);
        } else if (s_m.game.phase == GAME_PHASE_END && k == BTN_OK) {
            game_leave();
        } else if (k == BTN_BACK && s_m.game.phase != GAME_PHASE_END) {
            game_abort();
        }
        break;
    case SCR_GAME_REACT:
        if (s_m.game.phase == GAME_PHASE_END && k == BTN_OK) {
            game_leave();
        } else if (k == BTN_BACK && s_m.game.phase != GAME_PHASE_END) {
            game_abort();
        }
        break;
    case SCR_GAME_RUN:
        if (s_m.game.phase == GAME_PHASE_END) {
            /* 撞到時可能還按著跳躍鍵，剛結束的放開不算 */
            if (k == BTN_OK && app_now_ms() - s_m.game.phase_start_ms >= GAME_RUN_END_GUARD_MS) {
                game_leave();
            }
        } else if (k == BTN_BACK && s_m.game.phase != GAME_PHASE_SHOW) {
            game_abort();
        }
        break;
    case SCR_STATUS:
        if (k == BTN_LEFT || k == BTN_RIGHT) {
            s_m.status_page = wrap(s_m.status_page + (k == BTN_LEFT ? -1 : 1), 3);
            feedback(FB_CURSOR);
        } else {
            go(SCR_MENU);
            feedback(FB_BACK);
        }
        break;
    case SCR_SETTINGS:
        if (k == BTN_LEFT || k == BTN_RIGHT) {
            s_m.settings_index = wrap(s_m.settings_index + (k == BTN_LEFT ? -1 : 1), SET_COUNT);
            feedback(FB_CURSOR);
        } else if (k == BTN_OK) {
            settings_change();
        } else {
            settings_leave(SCR_MENU);
            feedback(FB_BACK);
        }
        break;
    case SCR_CONFIRM_RESET:
        if (k == BTN_OK) {
            settings_leave(SCR_HOME);
            do_reset();
        } else if (k == BTN_BACK) {
            go(SCR_SETTINGS);
            feedback(FB_BACK);
        }
        break;
    default:
        go(SCR_HOME);
        break;
    }
}

static void exit_lowpower(const char *reason)
{
    if (!s_lp_active && s_display_on) {
        return;
    }
    s_lp_active = false;
    xEventGroupClearBits(g_app_events, EVT_LOW_POWER);
    if (s_display_ok && !s_display_on) {
        api_ok(ssd1306_display_on(true), "ssd1306_display_on");
    }
    s_display_on = true;
    s_last_input_ms = app_now_ms();
    ui_log("[power] leave low power (%s), slept %lu times, total %llu ms\n", reason, (unsigned long)s_lp_count,
           (unsigned long long)(s_lp_total_us / 1000));
}

static void handle_button(const app_event_t *ev)
{
    uint8_t idx = ev->arg & 0x0F;
    button_action_t act = (button_action_t)(ev->arg >> 4);
    latency_add(&g_lat_button_queue, app_now_us32() - ev->stamp_us);
    uint32_t now = app_now_ms();
    s_last_input_ms = now;
    if (idx >= BTN_COUNT) {
        return;
    }
    uint8_t bit = BTN_BIT(idx);
    if (act == BUTTON_DOWN) {
        uint8_t before = s_mask;
        s_mask |= bit;
        if (before == 0) {
            bool swallow = s_lp_active || !s_display_on || (int32_t)(s_wake_swallow_until_ms - now) > 0;
            s_wake_swallow_until_ms = 0;
            if (swallow) {
                exit_lowpower("button");
                s_suppress = 0xFF;
                return;
            }
            s_suppress = 0;
        }
        if ((s_mask & COMBO_ACCEL_MASK) == COMBO_ACCEL_MASK) {
            s_suppress |= COMBO_ACCEL_MASK;
        }
        if ((s_mask & COMBO_STATS_MASK) == COMBO_STATS_MASK) {
            s_suppress |= COMBO_STATS_MASK;
        }
        if (!(s_suppress & bit) && idx == BTN_OK && s_m.screen == SCR_GAME_REACT) {
            react_press(ev->stamp_us);
        } else if (!(s_suppress & bit) && idx == BTN_OK && s_m.screen == SCR_GAME_RUN) {
            run_press();
        }
        return;
    }
    if (act == BUTTON_UP) {
        s_mask &= (uint8_t)~bit;
        return;
    }
    if (s_suppress & bit) {
        return;
    }
    on_key(idx, act == BUTTON_LONG);
}

static void handle_touch(void)
{
    pet_lock();
    pet_result_t r = pet_touch(pet_get(), app_now_ms());
    pet_unlock();
    refresh_pet();
    ui_log("[sensor] touch -> %s\n", pet_result_name(r));
    switch (r) {
    case PET_WOBBLE:
        start_anim(ANIM_WOBBLE, 600);
        feedback(FB_CRACK);
        toast("*tap tap*");
        break;
    case PET_ASLEEP:
        toast("Zzz...");
        break;
    case PET_ANNOYED:
        start_anim(ANIM_ANNOYED, 1500);
        feedback(FB_ANGRY);
        toast("Stop poking me!");
        break;
    case PET_LOVED:
        start_anim(ANIM_CUDDLE, 2000);
        feedback(FB_PURR);
        toast("Cuddle! CARE+");
        break;
    case PET_OK:
        start_anim(ANIM_LOVE, 1200);
        feedback(FB_PURR);
        break;
    default:
        break;
    }
}

static void handle_clap(const app_event_t *ev)
{
    if (ev->arg == 0) {
        bool vib_recent = vibration_is_active() || (esp_timer_get_time() - vibration_last_active_us() < (int64_t)SOUND_IGNORE_AFTER_AUDIO_MS * 1000);
        if (audio_mic_should_ignore() || vib_recent) {
            s_clap_ignored++;
            return;
        }
    }
    latency_add(&g_lat_clap_queue, app_now_us32() - ev->stamp_us);
    pet_lock();
    pet_result_t r = pet_clap(pet_get());
    pet_unlock();
    refresh_pet();
    ui_log("[sensor] clap%s -> %s (ignored so far %lu)\n", ev->arg ? " (wakeup)" : "", pet_result_name(r), (unsigned long)s_clap_ignored);
    switch (r) {
    case PET_WOKE_ANGRY:
        exit_lowpower("clap");
        start_anim(ANIM_ANGRY, 2000);
        feedback(FB_ANGRY);
        toast("Grr! Woke me up!");
        break;
    case PET_SURPRISED:
        start_anim(ANIM_SURPRISED, 1000);
        feedback(FB_PLAY);
        break;
    case PET_WOBBLE:
        start_anim(ANIM_WOBBLE, 600);
        break;
    default:
        break;
    }
}

static void handle_shake(const app_event_t *ev)
{
    bool hard = ev->arg != 0;
    pet_lock();
    pet_result_t r = pet_shake(pet_get(), hard);
    pet_unlock();
    refresh_pet();
    ui_log("[sensor] shake %s peak %d mg -> %s\n", hard ? "HARD" : "light", (int)ev->value, pet_result_name(r));
    switch (r) {
    case PET_WOBBLE:
        start_anim(ANIM_WOBBLE, 800);
        feedback(FB_CRACK);
        break;
    case PET_WOKE_ANGRY:
        exit_lowpower("shake");
        start_anim(ANIM_ANGRY, 2000);
        feedback(FB_ANGRY);
        toast("Grr! Woke me up!");
        break;
    case PET_DIZZY:
        start_anim(ANIM_DIZZY, 2500);
        feedback(FB_DIZZY);
        toast("So dizzy...");
        break;
    case PET_TIRED:
        toast("Too tired...");
        break;
    case PET_PLAYED:
        start_anim(ANIM_PLAY, 1500);
        feedback(FB_PLAY);
        toast("Wheee!");
        break;
    default:
        break;
    }
}

static void handle_flip(const app_event_t *ev)
{
    bool up = ev->arg != 0;
    pet_lock();
    pet_result_t r = pet_set_flipped(pet_get(), up);
    pet_unlock();
    refresh_pet();
    ui_log("[sensor] %s -> %s\n", up ? "upside down" : "upright", pet_result_name(r));
    if (r == PET_PROTEST) {
        start_anim(ANIM_PROTEST, 2000);
        feedback(FB_ANGRY);
        toast("Hey! Flip me back!");
    } else if (r == PET_OK && !up) {
        start_anim(ANIM_HAPPY, 1200);
        toast("Phew, thanks!");
    }
}

static void handle_light(const app_event_t *ev)
{
    bool dark = ev->arg != 0;
    pet_lock();
    pet_result_t r = pet_lights(pet_get(), dark);
    pet_unlock();
    refresh_pet();
    ui_log("[sensor] room %s (%d mV) -> %s\n", dark ? "DARK" : "BRIGHT", (int)ev->value, pet_result_name(r));
    switch (r) {
    case PET_FELL_ASLEEP:
        start_anim(ANIM_YAWN, 1500);
        feedback(FB_YAWN);
        toast("Dark... Zzz");
        pet_task_request_save();
        break;
    case PET_WOKE_UP:
        start_anim(ANIM_WAKE, 1000);
        feedback(FB_HAPPY);
        toast("Morning light!");
        break;
    case PET_TIRED:
        toast("Too sleepy...");
        break;
    default:
        break;
    }
}

static void handle_climate(const app_event_t *ev)
{
    float t = ev->value / 10.0f;
    ui_log("[sensor] climate %s %.1f C\n", ev->arg == CLIMATE_COLD ? "COLD" : (ev->arg == CLIMATE_HOT ? "HOT" : "OK"), (double)t);
    if (ev->arg == CLIMATE_COLD) {
        toast("Brr! %.1fC", (double)t);
        feedback(FB_SAD);
    } else if (ev->arg == CLIMATE_HOT) {
        toast("Too hot! %.1fC", (double)t);
        feedback(FB_SAD);
    } else {
        toast("Comfy %.1fC", (double)t);
    }
}

static void handle_pet_event(const app_event_t *ev)
{
    uint8_t from_stage = (uint8_t)(((uint16_t)ev->value) >> 8);
    uint8_t from_form = (uint8_t)(ev->value & 0xFF);
    refresh_pet();
    switch (ev->arg) {
    case PET_EVT_HATCHED:
        go(SCR_HOME);
        start_anim_from(ANIM_HATCH, 3500, from_stage, from_form);
        feedback(FB_HATCH);
        toast("It's hatching!");
        break;
    case PET_EVT_EVOLVED:
        go(SCR_HOME);
        start_anim_from(ANIM_EVOLVE, 4000, from_stage, from_form);
        feedback(FB_EVOLVE);
        toast("Evolved: %s", pet_form_name(s_m.pet.form));
        break;
    case PET_EVT_AGED:
        go(SCR_HOME);
        start_anim_from(ANIM_EVOLVE, 4000, from_stage, from_form);
        feedback(FB_EVOLVE);
        toast("Now an elder...");
        break;
    case PET_EVT_DIED:
        go(SCR_HOME);
        exit_lowpower("death");
        start_anim_from(ANIM_DIE, 3200, from_stage, from_form);
        feedback(FB_DEATH);
        toast("RIP: %s", pet_death_name(s_m.pet.death));
        break;
    case PET_EVT_GOT_SICK:
        start_anim(ANIM_SAD, 2000);
        feedback(FB_SICK);
        toast("I feel sick...");
        break;
    case PET_EVT_CURED:
        start_anim(ANIM_HAPPY, 1500);
        feedback(FB_HAPPY);
        toast("All better!");
        break;
    case PET_EVT_POOPED:
        feedback(FB_POOP);
        toast("Oops... poop!");
        break;
    case PET_EVT_HUNGRY:
        start_anim(ANIM_SAD, 1500);
        feedback(FB_HUNGRY);
        toast("I'm hungry!");
        break;
    case PET_EVT_SLEEPY:
        start_anim(ANIM_YAWN, 1500);
        feedback(FB_YAWN);
        toast("Sleepy...lights off?");
        break;
    case PET_EVT_FELL_ASLEEP:
        start_anim(ANIM_YAWN, 1500);
        toast("Zzz... good night");
        break;
    case PET_EVT_WOKE_UP:
        start_anim(ANIM_WAKE, 1000);
        feedback(FB_HAPPY);
        toast("Good morning!");
        break;
    case PET_EVT_CUDDLE:
        start_anim(ANIM_CUDDLE, 2500);
        feedback(FB_PURR);
        toast("Touch me please!");
        break;
    case PET_EVT_DANCE:
        start_anim(ANIM_DANCE, 4000);
        feedback(FB_DANCE);
        toast("Let's dance!");
        break;
    case PET_EVT_DREAM:
        start_anim(ANIM_DREAM, 3000);
        break;
    case PET_EVT_CARE_MISS:
        feedback(FB_CARE_MISS);
        toast("Care miss...");
        break;
    default:
        break;
    }
}

static void handle_remote(const app_event_t *ev)
{
    exit_lowpower("remote");
    switch (ev->arg) {
    case REMOTE_FEED:
        do_meal();
        break;
    case REMOTE_SNACK:
        do_snack();
        break;
    case REMOTE_CLEAN:
        do_clean();
        break;
    case REMOTE_BATH:
        do_bath();
        break;
    case REMOTE_MEDICINE:
        do_medicine();
        break;
    case REMOTE_RESET:
        do_reset();
        break;
    case REMOTE_HOME:
        go(SCR_HOME);
        break;
    default:
        break;
    }
}

static void handle_event(const app_event_t *ev)
{
    /* 摸頭、搖晃、翻轉也算操作（按鍵在 handle_button 裡更新） */
    if (ev->type == EV_TOUCH || ev->type == EV_SHAKE || ev->type == EV_FLIP) {
        s_last_input_ms = app_now_ms();
    }
    switch (ev->type) {
    case EV_BUTTON:
        handle_button(ev);
        break;
    case EV_TOUCH:
        handle_touch();
        break;
    case EV_CLAP:
        handle_clap(ev);
        break;
    case EV_SHAKE:
        handle_shake(ev);
        break;
    case EV_FLIP:
        handle_flip(ev);
        break;
    case EV_LIGHT:
        handle_light(ev);
        break;
    case EV_CLIMATE:
        handle_climate(ev);
        break;
    case EV_PET:
        handle_pet_event(ev);
        break;
    case EV_REMOTE:
        handle_remote(ev);
        break;
    default:
        break;
    }
}

static void update_combo(uint32_t now)
{
    combo_t c = COMBO_NONE;
    if ((s_mask & COMBO_ACCEL_MASK) == COMBO_ACCEL_MASK) {
        c = COMBO_ACCEL;
    } else if ((s_mask & COMBO_STATS_MASK) == COMBO_STATS_MASK) {
        c = COMBO_STATS;
    }
    if (c != s_combo) {
        s_combo = c;
        s_combo_start_ms = now;
        s_combo_fired = false;
    }
    s_m.combo_pct = 0;
    if (c == COMBO_NONE || s_combo_fired) {
        return;
    }
    uint32_t need = c == COMBO_ACCEL ? COMBO_TIME_ACCEL_MS : COMBO_STATS_MS;
    uint32_t held = now - s_combo_start_ms;
    if (held >= need) {
        s_combo_fired = true;
        if (c == COMBO_ACCEL) {
            toggle_time_accel();
        } else {
            console_print_stats();
            toast("Stats -> serial");
            feedback(FB_OK);
        }
    } else {
        s_m.combo_pct = (uint8_t)(held * 100 / need);
    }
}

static void update_walk(uint32_t now)
{
    const pet_t *p = &s_m.pet;
    bool can = s_m.screen == SCR_HOME && !anim_running() && pet_is_hatched(p) && !p->asleep && !p->sick &&
               !p->env.upside_down && p->env.climate == CLIMATE_OK;
    if (!can || (int32_t)(s_m.walk_pause_until_ms - now) > 0 || (s_m.frame % 3) != 0) {
        return;
    }
    s_m.pet_x += s_m.walk_dir;
    if (s_m.pet_x <= UI_WALK_MIN_X || s_m.pet_x >= UI_WALK_MAX_X) {
        s_m.pet_x = s_m.pet_x <= UI_WALK_MIN_X ? UI_WALK_MIN_X : UI_WALK_MAX_X;
        s_m.walk_dir = -s_m.walk_dir;
        s_m.walk_pause_until_ms = now + 800 + rnd(1200);
    } else if (rnd(100) < 2) {
        s_m.walk_pause_until_ms = now + 1000 + rnd(2000);
        if (rnd(2)) {
            s_m.walk_dir = -s_m.walk_dir;
        }
    }
}

static void update_outputs(void)
{
    const pet_t *p = &s_m.pet;
    bool want_bgm = g_settings.bgm && s_display_on && p->stage != PET_STAGE_DEAD && !p->asleep && s_m.screen != SCR_BOOT;
    if (want_bgm != s_bgm_on) {
        s_bgm_on = want_bgm;
        audio_set_bgm(want_bgm);
    }
    bool want_death = p->stage == PET_STAGE_DEAD && g_settings.volume > 0 && s_m.screen != SCR_BOOT;
    if (want_death != s_death_loop_on) {
        s_death_loop_on = want_death;
        audio_set_loop(want_death ? SFX_DEATH_LOOP : -1);
    }
    bool want_dim = s_m.sensors.dark || p->asleep;
    if (want_dim != s_dim) {
        s_dim = want_dim;
        if (s_display_ok) {
            api_ok(ssd1306_set_contrast(want_dim ? OLED_CONTRAST_NIGHT : OLED_CONTRAST_DAY), "ssd1306_set_contrast");
        }
    }
    s_m.display_dim = s_dim;
}

static bool any_button_raw(void)
{
    for (uint8_t i = 0; i < BTN_COUNT; i++) {
        if (buttons_raw_pressed(i)) {
            return true;
        }
    }
    return false;
}

static bool lowpower_conditions(void)
{
    const pet_t *p = &s_m.pet;
    return g_settings.lowpower && p->asleep && p->stage != PET_STAGE_DEAD && s_m.screen == SCR_HOME && s_mask == 0 && !any_button_raw();
}

static bool lowpower_busy(void)
{
    audio_stats_t as;
    audio_get_stats(&as);
    return as.i2s_on || (xEventGroupGetBits(g_app_events) & EVT_AUDIO_PLAYING) || vibration_is_active() || anim_running() ||
           uxQueueMessagesWaiting(g_input_event_queue) > 0;
}

static void lowpower_sleep(void)
{
    if (!s_lp_active) {
        s_lp_active = true;
        xEventGroupSetBits(g_app_events, EVT_LOW_POWER);
        if (s_display_ok) {
            api_ok(ssd1306_display_on(false), "ssd1306_display_on");
        }
        s_display_on = false;
        ui_log("[power] pet asleep and idle %lu ms -> light sleep cycles (timer %d s)\n", (unsigned long)(app_now_ms() - s_last_input_ms),
               LOWPOWER_WAKE_INTERVAL_S);
    }
    bool armed = api_ok(esp_sleep_enable_timer_wakeup((uint64_t)LOWPOWER_WAKE_INTERVAL_S * 1000000ULL), "timer wakeup");
    armed = api_ok(esp_sleep_enable_gpio_wakeup(), "gpio wakeup") && armed;
    if (s_uart_wake_ok) {
        api_ok(esp_sleep_enable_uart_wakeup(UART_NUM_0), "uart wakeup");
    }
    if (!armed) {
        g_settings.lowpower = 0;
        exit_lowpower("no wakeup source");
        return;
    }
    sensor_prepare_sleep();
    buttons_prepare_sleep();
    bool bus = i2c_bus_lock(I2C_MUTEX_WAIT_MS);
    app_log_lock();
    esp_err_t tx_err = uart_wait_tx_idle_polling(UART_NUM_0);
    int64_t t0 = esp_timer_get_time();
    esp_err_t err = esp_light_sleep_start();
    int64_t slept = esp_timer_get_time() - t0;
    app_log_unlock();
    api_ok(tx_err, "uart_wait_tx_idle_polling");
    if (bus) {
        i2c_bus_unlock();
    }
    uint32_t causes = esp_sleep_get_wakeup_causes();
    buttons_after_sleep();
    sensor_after_sleep();
    s_lp_count++;
    s_lp_total_us += (uint64_t)slept;
    pet_task_fast_forward(0);
    uint32_t now = app_now_ms();
    s_lp_window_until_ms = now + LOWPOWER_AWAKE_WINDOW_MS;
    if (!api_ok(err, "esp_light_sleep_start")) {
        exit_lowpower("error");
        return;
    }
    if (causes & (1u << ESP_SLEEP_WAKEUP_UART)) {
        exit_lowpower("uart");
    } else if (causes & (1u << ESP_SLEEP_WAKEUP_GPIO)) {
        if (any_button_raw()) {
            s_wake_swallow_until_ms = now + LOWPOWER_WAKE_SWALLOW_MS;
            exit_lowpower("button");
        } else {
            app_post_event(EV_CLAP, 1, 0);
        }
    }
}

static void update_lowpower(uint32_t now)
{
    /* 睡著的那一刻重新計時，先看得到睡覺畫面才關螢幕 */
    bool asleep = s_m.pet.asleep != 0;
    if (asleep && !s_was_asleep) {
        s_last_input_ms = now;
    }
    s_was_asleep = asleep;
    if (s_lp_active) {
        if (!lowpower_conditions()) {
            exit_lowpower("activity");
        } else if ((int32_t)(now - s_lp_window_until_ms) >= 0 && !lowpower_busy()) {
            lowpower_sleep();
        }
        return;
    }
    if (lowpower_conditions() && now - s_last_input_ms >= LOWPOWER_IDLE_MS && !lowpower_busy()) {
        lowpower_sleep();
    }
}

static void ui_tick(void)
{
    uint32_t now = app_now_ms();
    s_m.now_ms = now;
    s_m.frame++;
    refresh_pet();
    sensor_get_snapshot(&s_m.sensors);
    s_m.volume = g_settings.volume;
    s_m.bgm = g_settings.bgm;
    s_m.vibrate = g_settings.vibrate;
    s_m.lowpower = g_settings.lowpower;
    s_m.time_scale = pet_task_time_scale();

    update_combo(now);
    if (s_m.anim != ANIM_NONE && now - s_m.anim_start_ms >= s_m.anim_dur_ms) {
        s_m.anim = ANIM_NONE;
    }
    if (s_m.toast[0] && (int32_t)(s_m.toast_until_ms - now) <= 0) {
        s_m.toast[0] = 0;
    }
    if (s_m.screen == SCR_BOOT && (int32_t)(now - s_boot_until_ms) >= 0) {
        go(SCR_HOME);
    }
    if (s_m.screen != SCR_HOME && s_m.screen != SCR_BOOT && s_m.screen != SCR_GAME_REACT &&
        !(s_m.screen == SCR_GAME_RUN && s_m.game.phase != GAME_PHASE_ASK) && now - s_last_input_ms >= UI_MENU_TIMEOUT_MS) {
        if (s_m.screen == SCR_SETTINGS || s_m.screen == SCR_CONFIRM_RESET) {
            settings_leave(SCR_HOME);
        } else {
            go(SCR_HOME);
        }
    }
    game_tick(now);
    update_walk(now);
    update_outputs();

    if (s_display_ok && s_display_on) {
        ui_render(&s_m);
        api_ok(ssd1306_flush(), "ssd1306_flush");
    }
    if (s_go_stamp_pending && s_m.screen == SCR_GAME_REACT && s_m.game.phase == GAME_PHASE_GO) {
        s_m.game.go_shown_us = app_now_us32();
        s_go_stamp_pending = false;
    }
    update_lowpower(app_now_ms());
}

/* 跑酷進行中提高更新率讓捲動順暢，其他畫面維持 UI_FPS */
static TickType_t frame_ticks(void)
{
    uint32_t fps = (s_m.screen == SCR_GAME_RUN && s_m.game.phase == GAME_PHASE_GO) ? GAME_RUN_FPS : UI_FPS;
    TickType_t t = pdMS_TO_TICKS(1000 / fps);
    return t ? t : 1;
}

static void ui_task(void *arg)
{
    (void)arg;
    TickType_t next = xTaskGetTickCount();
    xEventGroupSetBits(g_app_events, EVT_READY_UI);
    for (;;) {
        TickType_t now = xTaskGetTickCount();
        int32_t remain = (int32_t)(next - now);
        if (remain > 0) {
            app_event_t ev;
            if (xQueueReceive(g_input_event_queue, &ev, (TickType_t)remain) == pdTRUE) {
                handle_event(&ev);
                continue;
            }
            now = xTaskGetTickCount();
            remain = (int32_t)(next - now);
        }
        TickType_t frame = frame_ticks();
        if (remain < -(int32_t)frame) {
            next = now + frame;
        } else {
            next += frame;
        }
        ui_tick();
    }
}

esp_err_t ui_task_start(bool display_ok, const boot_report_t *boot)
{
    memset(&s_m, 0, sizeof(s_m));
    s_display_ok = display_ok;
    gfx_bind(ssd1306_buffer());
    if (boot) {
        s_m.boot = *boot;
    }
    s_m.screen = SCR_BOOT;
    s_m.menu_index = MENU_FEED;
    s_m.pet_x = 40;
    s_m.walk_dir = 1;
    uint32_t now = app_now_ms();
    s_boot_until_ms = now + UI_BOOT_SCREEN_MS;
    s_last_input_ms = now;
    pet_snapshot(&s_m.pet);
    if (save_read_blob(RUN_BEST_KEY, RUN_BEST_VERSION, &s_run_best_ms, sizeof(s_run_best_ms)) != ESP_OK) {
        s_run_best_ms = 0;
    }
    if (display_ok) {
        api_ok(ssd1306_set_contrast(OLED_CONTRAST_DAY), "ssd1306_set_contrast");
    }
    uart_wakeup_cfg_t wake = {
        .wakeup_mode = UART_WK_MODE_ACTIVE_THRESH,
        .rx_edge_threshold = LOWPOWER_UART_WAKE_EDGES,
    };
    s_uart_wake_ok = api_ok(uart_wakeup_setup(UART_NUM_0, &wake), "uart_wakeup_setup");
    if (xTaskCreatePinnedToCore(ui_task, "ui", TASK_UI_STACK, NULL, TASK_UI_PRIO, NULL, TASK_UI_CORE) != pdPASS) {
        return ESP_ERR_NO_MEM;
    }
    return ESP_OK;
}
