#include "app_shared.h"

#include "app_config.h"
#include "esp_timer.h"
#include "storage/save.h"

#define SETTINGS_KEY     "cfg"
#define SETTINGS_VERSION 1

QueueHandle_t g_input_event_queue;
QueueHandle_t g_audio_cmd_queue;
SemaphoreHandle_t g_pet_mutex;
SemaphoreHandle_t g_log_mutex;
EventGroupHandle_t g_app_events;
app_settings_t g_settings;
latency_stat_t g_lat_button_queue;
latency_stat_t g_lat_clap_queue;
latency_stat_t g_lat_motion_notify;

esp_err_t app_shared_init(void)
{
    g_input_event_queue = xQueueCreate(INPUT_QUEUE_LEN, sizeof(app_event_t));
    g_pet_mutex = xSemaphoreCreateMutex();
    g_log_mutex = xSemaphoreCreateMutex();
    g_app_events = xEventGroupCreate();
    if (!g_input_event_queue || !g_pet_mutex || !g_log_mutex || !g_app_events) {
        return ESP_ERR_NO_MEM;
    }
    settings_defaults(&g_settings);
    return ESP_OK;
}

uint32_t app_now_ms(void)
{
    return (uint32_t)(esp_timer_get_time() / 1000);
}

uint32_t app_now_us32(void)
{
    return (uint32_t)esp_timer_get_time();
}

bool app_post_event(uint8_t type, uint8_t arg, int16_t value)
{
    app_event_t ev = {
        .type = type,
        .arg = arg,
        .value = value,
        .stamp_us = app_now_us32(),
    };
    return xQueueSend(g_input_event_queue, &ev, pdMS_TO_TICKS(10)) == pdTRUE;
}

bool app_post_event_from_isr(uint8_t type, uint8_t arg, int16_t value)
{
    app_event_t ev = {
        .type = type,
        .arg = arg,
        .value = value,
        .stamp_us = (uint32_t)esp_timer_get_time(),
    };
    BaseType_t woken = pdFALSE;
    xQueueSendFromISR(g_input_event_queue, &ev, &woken);
    return woken == pdTRUE;
}

void latency_add(latency_stat_t *s, uint32_t us)
{
    s->count++;
    s->last_us = us;
    s->sum_us += us;
    if (us > s->max_us) {
        s->max_us = us;
    }
}

void app_log_lock(void)
{
    xSemaphoreTake(g_log_mutex, portMAX_DELAY);
}

void app_log_unlock(void)
{
    xSemaphoreGive(g_log_mutex);
}

void settings_defaults(app_settings_t *s)
{
    s->volume = AUDIO_DEFAULT_VOLUME;
    s->bgm = 1;
    s->vibrate = 1;
    s->lowpower = LOWPOWER_DEFAULT_ON;
    s->log = 1;
    s->reserved[0] = s->reserved[1] = s->reserved[2] = 0;
    s->time_scale = 1;
}

void settings_load(void)
{
    app_settings_t s;
    if (save_read_blob(SETTINGS_KEY, SETTINGS_VERSION, &s, sizeof(s)) == ESP_OK) {
        if (s.volume > 3) {
            s.volume = AUDIO_DEFAULT_VOLUME;
        }
        if (s.time_scale == 0 || s.time_scale > TIME_SCALE_MAX) {
            s.time_scale = 1;
        }
        g_settings = s;
    }
}

void settings_save(void)
{
    app_settings_t s = g_settings;
    save_write_blob(SETTINGS_KEY, SETTINGS_VERSION, &s, sizeof(s));
}
