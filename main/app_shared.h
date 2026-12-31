#pragma once

#include <stdbool.h>
#include <stdint.h>
#include "esp_err.h"
#include "freertos/FreeRTOS.h"
#include "freertos/event_groups.h"
#include "freertos/queue.h"
#include "freertos/semphr.h"

#define EVT_SLEEPING        BIT0
#define EVT_SICK            BIT1
#define EVT_AUDIO_PLAYING   BIT2
#define EVT_TIME_ACCEL      BIT3
#define EVT_DEAD            BIT4
#define EVT_LOW_POWER       BIT5
#define EVT_DARK            BIT6
#define EVT_READY_AUDIO     BIT8
#define EVT_READY_SENSOR    BIT9
#define EVT_READY_MOTION    BIT10
#define EVT_READY_UI        BIT11
#define EVT_READY_PET       BIT12
#define EVT_READY_CONSOLE   BIT13
#define EVT_READY_ALL       (EVT_READY_AUDIO | EVT_READY_SENSOR | EVT_READY_MOTION | EVT_READY_UI | EVT_READY_PET | EVT_READY_CONSOLE)

typedef enum {
    EV_NONE = 0,
    EV_BUTTON,
    EV_TOUCH,
    EV_CLAP,
    EV_SHAKE,
    EV_FLIP,
    EV_LIGHT,
    EV_CLIMATE,
    EV_PET,
    EV_REMOTE,
} app_event_type_t;

typedef enum {
    REMOTE_FEED = 0,
    REMOTE_SNACK,
    REMOTE_CLEAN,
    REMOTE_BATH,
    REMOTE_MEDICINE,
    REMOTE_RESET,
    REMOTE_HOME,
} remote_action_t;

typedef struct {
    uint8_t type;
    uint8_t arg;
    int16_t value;
    uint32_t stamp_us;
} app_event_t;

typedef struct {
    uint8_t volume;
    uint8_t bgm;
    uint8_t vibrate;
    uint8_t lowpower;
    uint8_t log;
    uint8_t reserved[3];
    uint16_t time_scale;
} app_settings_t;

typedef struct {
    uint32_t count;
    uint32_t last_us;
    uint32_t max_us;
    uint64_t sum_us;
} latency_stat_t;

extern QueueHandle_t g_input_event_queue;
extern QueueHandle_t g_audio_cmd_queue;
extern SemaphoreHandle_t g_pet_mutex;
extern SemaphoreHandle_t g_log_mutex;
extern EventGroupHandle_t g_app_events;
extern app_settings_t g_settings;
extern latency_stat_t g_lat_button_queue;
extern latency_stat_t g_lat_clap_queue;
extern latency_stat_t g_lat_motion_notify;

esp_err_t app_shared_init(void);
uint32_t app_now_ms(void);
uint32_t app_now_us32(void);
bool app_post_event(uint8_t type, uint8_t arg, int16_t value);
bool app_post_event_from_isr(uint8_t type, uint8_t arg, int16_t value);
void latency_add(latency_stat_t *s, uint32_t us);
void app_log_lock(void);
void app_log_unlock(void);
void settings_defaults(app_settings_t *s);
void settings_load(void);
void settings_save(void);
