#include "sensor_task.h"

#include <math.h>
#include <string.h>
#include "app_config.h"
#include "app_shared.h"
#include "drivers/light.h"
#include "drivers/mpu6050.h"
#include "drivers/sound.h"
#include "drivers/touch.h"
#include "drivers/vibration.h"
#include "esp_timer.h"
#include "freertos/FreeRTOS.h"
#include "freertos/task.h"
#include "pet/pet_state.h"
#include "pet_task.h"

static sensor_hw_t s_hw;
static sensor_snapshot_t s_snap;
static portMUX_TYPE s_snap_lock = portMUX_INITIALIZER_UNLOCKED;
static TaskHandle_t s_motion_task;
static volatile uint32_t s_isr_stamp;
static volatile uint32_t s_motion_irqs;
static volatile bool s_cal_request;
static volatile bool s_temp_override;
static volatile float s_temp_override_c;

#define SNAP_LOCK()   portENTER_CRITICAL(&s_snap_lock)
#define SNAP_UNLOCK() portEXIT_CRITICAL(&s_snap_lock)

static float up_component(float ax, float ay, float az)
{
    float v = (MPU_UP_AXIS == 0) ? ax : ((MPU_UP_AXIS == 1) ? ay : az);
    return v * (float)MPU_UP_SIGN;
}

static int darkness_mv(int mv)
{
    return LIGHT_DARK_IS_HIGH ? mv : (3300 - mv);
}

static void mpu_isr(void *arg)
{
    (void)arg;
    s_isr_stamp = (uint32_t)esp_timer_get_time();
    s_motion_irqs++;
    BaseType_t woken = pdFALSE;
    if (s_motion_task) {
        vTaskNotifyGiveFromISR(s_motion_task, &woken);
    }
    portYIELD_FROM_ISR(woken);
}

static void sensor_task(void *arg)
{
    (void)arg;
    TickType_t last = xTaskGetTickCount();
    uint32_t next_light = 0;
    uint32_t next_orient = 0;
    uint32_t next_temp = 0;
    bool dark = false;
    int dark_candidate = -1;
    uint32_t dark_since = 0;
    bool flipped = false;
    int flip_count = 0;
    uint8_t climate = CLIMATE_OK;
    uint32_t last_touch_ms = 0;
    uint32_t touches = 0;
    xEventGroupSetBits(g_app_events, EVT_READY_SENSOR);
    for (;;) {
        EventBits_t bits = xEventGroupGetBits(g_app_events);
        uint32_t period = (bits & EVT_SLEEPING) ? SENSOR_SLEEP_PERIOD_MS : SENSOR_PERIOD_MS;
        vTaskDelayUntil(&last, pdMS_TO_TICKS(period));
        uint32_t now = app_now_ms();

        if (s_cal_request && s_hw.touch_ok) {
            s_cal_request = false;
            touch_recalibrate();
        }

        if (s_hw.touch_ok) {
            touch_reading_t tr;
            if (touch_poll(&tr) == ESP_OK) {
                if (tr.changed && tr.pressed && now - last_touch_ms >= TOUCH_MIN_GAP_MS) {
                    last_touch_ms = now;
                    touches++;
                    app_post_event(EV_TOUCH, 0, 0);
                }
                SNAP_LOCK();
                s_snap.touch_value = tr.value;
                s_snap.touch_baseline = tr.baseline;
                s_snap.touch_threshold = tr.threshold;
                s_snap.touch_pressed = tr.pressed;
                s_snap.touches = touches;
                SNAP_UNLOCK();
            }
        }

        if (s_hw.light_ok && (int32_t)(now - next_light) >= 0) {
            next_light = now + SENSOR_LIGHT_MS;
            light_reading_t lr;
            if (light_read(&lr) == ESP_OK) {
                int d = darkness_mv(lr.mv_filtered);
                bool want = dark ? (d > LIGHT_DARK_OFF_MV) : (d > LIGHT_DARK_ON_MV);
                if (want != dark) {
                    if (dark_candidate != (int)want) {
                        dark_candidate = want;
                        dark_since = now;
                    } else if (now - dark_since >= LIGHT_CONFIRM_MS) {
                        dark = want;
                        dark_candidate = -1;
                        if (dark) {
                            xEventGroupSetBits(g_app_events, EVT_DARK);
                        } else {
                            xEventGroupClearBits(g_app_events, EVT_DARK);
                        }
                        app_post_event(EV_LIGHT, dark ? 1 : 0, (int16_t)lr.mv_filtered);
                    }
                } else {
                    dark_candidate = -1;
                }
                SNAP_LOCK();
                s_snap.light_raw = lr.raw;
                s_snap.light_mv = lr.mv;
                s_snap.light_mv_filtered = lr.mv_filtered;
                s_snap.dark = dark;
                SNAP_UNLOCK();
            }
        }

        if (s_hw.mpu_ok && (int32_t)(now - next_orient) >= 0) {
            next_orient = now + SENSOR_ORIENT_MS;
            float ax, ay, az;
            if (mpu6050_read_accel(&ax, &ay, &az) == ESP_OK) {
                float up = up_component(ax, ay, az);
                if (!flipped) {
                    flip_count = (up < FLIP_ON_G) ? flip_count + 1 : 0;
                    if (flip_count >= SENSOR_FLIP_CONFIRM) {
                        flipped = true;
                        flip_count = 0;
                        app_post_event(EV_FLIP, 1, 0);
                    }
                } else {
                    flip_count = (up > FLIP_OFF_G) ? flip_count + 1 : 0;
                    if (flip_count >= SENSOR_FLIP_CONFIRM) {
                        flipped = false;
                        flip_count = 0;
                        app_post_event(EV_FLIP, 0, 0);
                    }
                }
                SNAP_LOCK();
                s_snap.ax = ax;
                s_snap.ay = ay;
                s_snap.az = az;
                s_snap.upside_down = flipped;
                SNAP_UNLOCK();
            }
        }

        if ((s_hw.mpu_ok || s_temp_override) && (int32_t)(now - next_temp) >= 0) {
            next_temp = now + SENSOR_TEMP_MS;
            mpu6050_sample_t smp;
            bool ok = s_temp_override;
            if (ok) {
                smp.temp_c = s_temp_override_c - TEMP_OFFSET_C;
            } else {
                ok = mpu6050_read(&smp) == ESP_OK;
            }
            if (ok) {
                float t = smp.temp_c + TEMP_OFFSET_C;
                uint8_t nc = climate;
                if (climate != CLIMATE_COLD && t < TEMP_COLD_C) {
                    nc = CLIMATE_COLD;
                } else if (climate == CLIMATE_COLD && t > TEMP_COLD_C + TEMP_HYST_C) {
                    nc = CLIMATE_OK;
                }
                if (nc != CLIMATE_HOT && t > TEMP_HOT_C) {
                    nc = CLIMATE_HOT;
                } else if (nc == CLIMATE_HOT && t < TEMP_HOT_C - TEMP_HYST_C) {
                    nc = CLIMATE_OK;
                }
                pet_lock();
                pet_set_climate(pet_get(), nc, t, true);
                pet_unlock();
                if (nc != climate) {
                    climate = nc;
                    app_post_event(EV_CLIMATE, nc, (int16_t)(t * 10.0f));
                }
                SNAP_LOCK();
                s_snap.temp_c = t;
                s_snap.climate = climate;
                SNAP_UNLOCK();
            }
        }

        SNAP_LOCK();
        s_snap.period_ms = period;
        s_snap.loops++;
        SNAP_UNLOCK();
    }
}

static void motion_task(void *arg)
{
    (void)arg;
    uint32_t last_shake_ms = 0;
    uint32_t poll_hits = 0;
    uint32_t shakes = 0;
    xEventGroupSetBits(g_app_events, EVT_READY_MOTION);
    for (;;) {
        EventBits_t bits = xEventGroupGetBits(g_app_events);
        uint32_t wait = (bits & EVT_SLEEPING) ? MOTION_POLL_SLEEP_MS : MOTION_POLL_MS;
        uint32_t n = ulTaskNotifyTake(pdTRUE, pdMS_TO_TICKS(wait));
        if (!s_hw.mpu_ok) {
            continue;
        }
        if (n > 0) {
            latency_add(&g_lat_motion_notify, app_now_us32() - s_isr_stamp);
        }
        uint8_t st = 0;
        if (mpu6050_read_int_status(&st) != ESP_OK) {
            continue;
        }
        if (n == 0 && !(st & MPU6050_INT_MOTION)) {
            continue;
        }
        if (n == 0) {
            poll_hits++;
        }
        uint32_t now = app_now_ms();
        bool vib_recent = vibration_is_active() || (esp_timer_get_time() - vibration_last_active_us() < (int64_t)SHAKE_IGNORE_AFTER_VIB_MS * 1000);
        if (now - last_shake_ms < SHAKE_COOLDOWN_MS || vib_recent) {
            continue;
        }
        float peak = 0.0f;
        int swings = 0;
        int last_sign = 0;
        int samples = MOTION_WINDOW_MS / MOTION_SAMPLE_MS;
        TickType_t t = xTaskGetTickCount();
        for (int i = 0; i < samples; i++) {
            float ax, ay, az;
            if (mpu6050_read_accel(&ax, &ay, &az) == ESP_OK) {
                float dev = sqrtf(ax * ax + ay * ay + az * az) - 1.0f;
                float adev = fabsf(dev);
                if (adev > peak) {
                    peak = adev;
                }
                if (adev > SHAKE_LIGHT_G * 0.5f) {
                    int sign = dev > 0.0f ? 1 : -1;
                    if (last_sign != 0 && sign != last_sign) {
                        swings++;
                    }
                    last_sign = sign;
                }
            }
            vTaskDelayUntil(&t, pdMS_TO_TICKS(MOTION_SAMPLE_MS));
        }
        mpu6050_read_int_status(&st);
        ulTaskNotifyTake(pdTRUE, 0);
        int hard = -1;
        if (peak >= SHAKE_HARD_G && swings >= 1) {
            hard = 1;
        } else if (peak >= SHAKE_LIGHT_G && swings >= SHAKE_MIN_SWINGS) {
            hard = 0;
        }
        if (hard >= 0) {
            last_shake_ms = app_now_ms();
            shakes++;
            app_post_event(EV_SHAKE, (uint8_t)hard, (int16_t)(peak * 1000.0f));
        }
        SNAP_LOCK();
        s_snap.last_shake_g = peak;
        s_snap.last_shake_hard = hard > 0;
        s_snap.last_shake_swings = (uint8_t)(swings > 255 ? 255 : swings);
        s_snap.shakes = shakes;
        s_snap.motion_poll_hits = poll_hits;
        SNAP_UNLOCK();
    }
}

esp_err_t sensor_task_start(const sensor_hw_t *hw)
{
    s_hw = *hw;
    memset(&s_snap, 0, sizeof(s_snap));
    s_snap.light_ok = hw->light_ok;
    s_snap.touch_ok = hw->touch_ok;
    s_snap.mpu_ok = hw->mpu_ok;
    s_snap.sound_ok = hw->sound_ok;
    if (xTaskCreatePinnedToCore(motion_task, "motion", TASK_MOTION_STACK, NULL, TASK_MOTION_PRIO, &s_motion_task, TASK_MOTION_CORE) != pdPASS) {
        return ESP_ERR_NO_MEM;
    }
    if (hw->mpu_ok) {
        esp_err_t err = mpu6050_attach_int_pin(PIN_MPU_INT, mpu_isr, NULL);
        if (err == ESP_OK) {
            err = mpu6050_config_motion_interrupt(MPU_MOTION_THRESHOLD, MPU_MOTION_DURATION_MS);
        }
        if (err != ESP_OK) {
            return err;
        }
    }
    if (xTaskCreatePinnedToCore(sensor_task, "sensor", TASK_SENSOR_STACK, NULL, TASK_SENSOR_PRIO, NULL, TASK_SENSOR_CORE) != pdPASS) {
        return ESP_ERR_NO_MEM;
    }
    return ESP_OK;
}

void sensor_get_snapshot(sensor_snapshot_t *out)
{
    SNAP_LOCK();
    *out = s_snap;
    SNAP_UNLOCK();
    out->motion_irqs = s_motion_irqs;
    out->claps = sound_trigger_count();
    out->sound_level = (int8_t)sound_level();
    out->sound_active_level = (uint8_t)sound_active_level();
}

void sensor_request_touch_calibration(void)
{
    s_cal_request = true;
}

void sensor_override_temperature(bool enable, float temp_c)
{
    s_temp_override_c = temp_c;
    s_temp_override = enable;
}

void sensor_prepare_sleep(void)
{
    if (s_hw.touch_ok) {
        touch_prepare_sleep();
    }
    if (s_hw.mpu_ok) {
        mpu6050_set_int_pin_enabled(false);
    }
    if (s_hw.sound_ok) {
        sound_prepare_sleep();
    }
}

void sensor_after_sleep(void)
{
    if (s_hw.sound_ok) {
        sound_after_sleep();
    }
    if (s_hw.mpu_ok) {
        uint8_t st;
        mpu6050_read_int_status(&st);
        mpu6050_set_int_pin_enabled(true);
    }
    if (s_hw.touch_ok) {
        touch_after_sleep();
    }
}
