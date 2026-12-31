#include "pet_task.h"

#include <stdio.h>
#include <string.h>
#include "app_config.h"
#include "app_shared.h"
#include "esp_random.h"
#include "esp_timer.h"
#include "freertos/FreeRTOS.h"
#include "freertos/task.h"
#include "freertos/timers.h"
#include "storage/save.h"

#define PET_SAVE_KEY     "pet"
#define PET_SAVE_VERSION 3

#define IMPORTANT_EVENTS (PET_EVT_BIT(PET_EVT_HATCHED) | PET_EVT_BIT(PET_EVT_EVOLVED) | PET_EVT_BIT(PET_EVT_AGED) | \
                          PET_EVT_BIT(PET_EVT_DIED) | PET_EVT_BIT(PET_EVT_GOT_SICK) | PET_EVT_BIT(PET_EVT_CURED) | \
                          PET_EVT_BIT(PET_EVT_FELL_ASLEEP))

static pet_t s_pet;
static TaskHandle_t s_task;
static TimerHandle_t s_timer;
static volatile uint16_t s_time_scale = 1;
static volatile bool s_save_request;
static volatile bool s_reset_request;
static uint32_t s_ff_seconds;
static portMUX_TYPE s_ff_lock = portMUX_INITIALIZER_UNLOCKED;
static uint32_t s_ticks;

void pet_lock(void)
{
    xSemaphoreTake(g_pet_mutex, portMAX_DELAY);
}

void pet_unlock(void)
{
    xSemaphoreGive(g_pet_mutex);
}

pet_t *pet_get(void)
{
    return &s_pet;
}

void pet_snapshot(pet_t *out)
{
    pet_lock();
    *out = s_pet;
    pet_unlock();
}

void pet_task_set_time_scale(uint16_t scale)
{
    if (scale < 1) {
        scale = 1;
    }
    if (scale > TIME_SCALE_MAX) {
        scale = TIME_SCALE_MAX;
    }
    s_time_scale = scale;
    g_settings.time_scale = scale;
    if (s_timer) {
        uint32_t period = PET_TICK_MS / scale;
        if (period < 10) {
            period = 10;
        }
        xTimerChangePeriod(s_timer, pdMS_TO_TICKS(period), 0);
    }
    if (scale > 1) {
        xEventGroupSetBits(g_app_events, EVT_TIME_ACCEL);
    } else {
        xEventGroupClearBits(g_app_events, EVT_TIME_ACCEL);
    }
}

uint16_t pet_task_time_scale(void)
{
    return s_time_scale;
}

void pet_task_fast_forward(uint32_t seconds)
{
    portENTER_CRITICAL(&s_ff_lock);
    s_ff_seconds += seconds;
    portEXIT_CRITICAL(&s_ff_lock);
    if (s_task) {
        xTaskNotifyGive(s_task);
    }
}

static uint32_t take_fast_forward(void)
{
    portENTER_CRITICAL(&s_ff_lock);
    uint32_t v = s_ff_seconds;
    s_ff_seconds = 0;
    portEXIT_CRITICAL(&s_ff_lock);
    return v;
}

void pet_task_request_save(void)
{
    s_save_request = true;
}

void pet_task_reset(void)
{
    s_reset_request = true;
    if (s_task) {
        xTaskNotifyGive(s_task);
    }
}

uint32_t pet_task_tick_count(void)
{
    return s_ticks;
}

esp_err_t pet_task_save_now(void)
{
    pet_t copy;
    pet_snapshot(&copy);
    pet_clear_runtime(&copy);
    return save_write_blob(PET_SAVE_KEY, PET_SAVE_VERSION, &copy, sizeof(copy));
}

esp_err_t pet_task_erase_save(void)
{
    return save_erase_key(PET_SAVE_KEY);
}

static void sync_event_bits(const pet_t *p)
{
    EventBits_t set = 0;
    EventBits_t clr = 0;
    if (p->asleep) {
        set |= EVT_SLEEPING;
    } else {
        clr |= EVT_SLEEPING;
    }
    if (p->sick) {
        set |= EVT_SICK;
    } else {
        clr |= EVT_SICK;
    }
    if (p->stage == PET_STAGE_DEAD) {
        set |= EVT_DEAD;
    } else {
        clr |= EVT_DEAD;
    }
    if (set) {
        xEventGroupSetBits(g_app_events, set);
    }
    if (clr) {
        xEventGroupClearBits(g_app_events, clr);
    }
}

static void format_age(uint32_t s, char *buf, size_t n)
{
    snprintf(buf, n, "%lud%02luh%02lum", (unsigned long)(s / 86400), (unsigned long)((s / 3600) % 24), (unsigned long)((s / 60) % 60));
}

void pet_task_print_status(void)
{
    pet_t p;
    pet_snapshot(&p);
    char age[24];
    format_age(p.age_s, age, sizeof(age));
    app_log_lock();
    printf("[pet] x%-4u %-5s %-6s | FULL %3d MOOD %3d CLEAN %3d ENERGY %3d HEALTH %3d | age %s wt %u care %ld poop %u%s%s%s calls 0x%02X\n",
           (unsigned)s_time_scale, pet_stage_name(p.stage), pet_form_name(p.form),
           pet_stat_int(&p, STAT_SATIETY), pet_stat_int(&p, STAT_MOOD), pet_stat_int(&p, STAT_CLEAN),
           pet_stat_int(&p, STAT_ENERGY), pet_stat_int(&p, STAT_HEALTH), age, (unsigned)p.weight, (long)p.care,
           (unsigned)p.poop, p.sick ? " SICK" : "", p.asleep ? " SLEEP" : "", p.treat_s ? " TREAT" : "", p.calls);
    app_log_unlock();
}

static void timer_cb(TimerHandle_t t)
{
    (void)t;
    xTaskNotifyGive(s_task);
}

static void post_events(uint32_t events, int16_t prev)
{
    for (int e = 0; e < PET_EVT_COUNT; e++) {
        if (events & PET_EVT_BIT(e)) {
            app_post_event(EV_PET, (uint8_t)e, prev);
            app_log_lock();
            printf("[pet] event %s\n", pet_event_name((pet_event_t)e));
            app_log_unlock();
        }
    }
}

static void pet_task(void *arg)
{
    (void)arg;
    int64_t last_us = esp_timer_get_time();
    uint64_t frac_us = 0;
    int64_t last_save_us = last_us;
    int64_t last_log_us = last_us;
    xEventGroupSetBits(g_app_events, EVT_READY_PET);
    for (;;) {
        ulTaskNotifyTake(pdTRUE, portMAX_DELAY);
        int64_t now = esp_timer_get_time();
        uint64_t real_us = (uint64_t)(now - last_us);
        last_us = now;
        s_ticks++;

        if (s_reset_request) {
            s_reset_request = false;
            pet_lock();
            uint16_t gen = s_pet.generation + 1;
            pet_init(&s_pet, esp_random(), gen);
            pet_unlock();
            s_save_request = true;
        }

        uint64_t sim_us = real_us * s_time_scale + frac_us;
        uint32_t dt = (uint32_t)(sim_us / 1000000ULL);
        frac_us = sim_us % 1000000ULL;
        dt += take_fast_forward();

        uint32_t events = 0;
        pet_lock();
        int16_t prev = (int16_t)((s_pet.stage << 8) | s_pet.form);
        if (dt > 0) {
            events = pet_update(&s_pet, dt);
        }
        if (events & PET_EVT_BIT(PET_EVT_CUDDLE)) {
            pet_start_cuddle(&s_pet, app_now_ms() + PET_CUDDLE_WINDOW_MS);
        }
        sync_event_bits(&s_pet);
        pet_unlock();

        if (events) {
            post_events(events, prev);
        }
        if (events & IMPORTANT_EVENTS) {
            s_save_request = true;
        }
        if (s_save_request || now - last_save_us >= (int64_t)SAVE_INTERVAL_S * 1000000) {
            s_save_request = false;
            last_save_us = now;
            esp_err_t err = pet_task_save_now();
            app_log_lock();
            printf("[save] NVS write %s (total %lu)\n", err == ESP_OK ? "OK" : esp_err_to_name(err), (unsigned long)save_write_count());
            app_log_unlock();
        }
        if (g_settings.log && now - last_log_us >= (int64_t)STATUS_LOG_PERIOD_MS * 1000) {
            last_log_us = now;
            pet_task_print_status();
        }
    }
}

esp_err_t pet_task_start(void)
{
    pet_t loaded;
    esp_err_t err = save_read_blob(PET_SAVE_KEY, PET_SAVE_VERSION, &loaded, sizeof(loaded));
    if (err == ESP_OK) {
        s_pet = loaded;
        pet_clear_runtime(&s_pet);
        printf("[save] loaded pet: %s %s age %lus gen %u\n", pet_stage_name(s_pet.stage), pet_form_name(s_pet.form),
               (unsigned long)s_pet.age_s, (unsigned)s_pet.generation);
    } else {
        pet_init(&s_pet, esp_random(), 1);
        printf("[save] no valid save (%s), starting from an egg\n", esp_err_to_name(err));
    }
    sync_event_bits(&s_pet);
    if (xTaskCreatePinnedToCore(pet_task, "pet", TASK_PET_STACK, NULL, TASK_PET_PRIO, &s_task, TASK_PET_CORE) != pdPASS) {
        return ESP_ERR_NO_MEM;
    }
    s_timer = xTimerCreate("pet_tick", pdMS_TO_TICKS(PET_TICK_MS), pdTRUE, NULL, timer_cb);
    if (s_timer == NULL) {
        return ESP_ERR_NO_MEM;
    }
    if (xTimerStart(s_timer, pdMS_TO_TICKS(100)) != pdPASS) {
        return ESP_FAIL;
    }
    pet_task_set_time_scale(g_settings.time_scale);
    return ESP_OK;
}
