#pragma once

#define APP_NAME                    "MOCHI"
#define APP_VERSION                 "1.0.0"

#define PIN_I2C_SDA                 21
#define PIN_I2C_SCL                 22
#define PIN_MPU_INT                 4
#define PIN_I2S_LRC                 25
#define PIN_I2S_BCLK                26
#define PIN_I2S_DIN                 27
#define PIN_LIGHT_AO                34
#define PIN_SOUND_DO                35
#define PIN_VIBRATION               32
#define PIN_TOUCH                   33
#define PIN_BTN_LEFT                13
#define PIN_BTN_RIGHT               14
#define PIN_BTN_OK                  16
#define PIN_BTN_BACK                17

#define BTN_LEFT                    0
#define BTN_RIGHT                   1
#define BTN_OK                      2
#define BTN_BACK                    3
#define BTN_COUNT                   4

#define I2C_PORT_NUM                0
#define I2C_FREQ_HZ                 400000
#define I2C_TIMEOUT_MS              50
#define I2C_MUTEX_WAIT_MS           200
#define OLED_I2C_ADDR               0x3C
#define OLED_COLUMN_OFFSET          0
#define OLED_CONTRAST_DAY           0xCF
#define OLED_CONTRAST_NIGHT         0x05
#define MPU_I2C_ADDR                0x68

#define LIGHT_ADC_CHANNEL           6
#define LIGHT_EMA_ALPHA             0.20f
#define LIGHT_DARK_IS_HIGH          1
#define LIGHT_DARK_ON_MV            2200
#define LIGHT_DARK_OFF_MV           1700
#define LIGHT_CONFIRM_MS            2000

#define TOUCH_CHANNEL               8
#define TOUCH_CAL_SAMPLES           16
#define TOUCH_ACTIVE_RATIO          0.85f
#define TOUCH_RELEASE_RATIO         0.92f
#define TOUCH_MIN_GAP_MS            250

#define SOUND_ACTIVE_LEVEL          (-1)
#define SOUND_DEBOUNCE_MS           250
#define SOUND_IGNORE_AFTER_AUDIO_MS 350

#define MPU_ACCEL_FS_G              8
#define MPU_MOTION_THRESHOLD        12
#define MPU_MOTION_DURATION_MS      1
#define MPU_UP_AXIS                 2
#define MPU_UP_SIGN                 1
#define MOTION_POLL_MS              200
#define MOTION_POLL_SLEEP_MS        1000
#define MOTION_WINDOW_MS            400
#define MOTION_SAMPLE_MS            10
#define SHAKE_LIGHT_G               0.45f
#define SHAKE_HARD_G                1.60f
#define SHAKE_MIN_SWINGS            2
#define SHAKE_COOLDOWN_MS           1200
#define SHAKE_IGNORE_AFTER_VIB_MS   300
#define FLIP_ON_G                   (-0.55f)
#define FLIP_OFF_G                  0.30f
#define TEMP_OFFSET_C               (-2.0f)
#define TEMP_COLD_C                 18.0f
#define TEMP_HOT_C                  33.0f
#define TEMP_HYST_C                 1.0f

#define VIB_PWM_FREQ_HZ             1000
#define VIB_PWM_BITS                10
#define VIB_LEDC_TIMER              0
#define VIB_LEDC_CHANNEL            0
#define VIB_MIN_DUTY_PCT            60  /* 震動強度下限 %；1~100% 會對應到 下限~100%，越大整體越強 */

#define AUDIO_SAMPLE_RATE           16000
#define AUDIO_CHUNK_FRAMES          160
#define AUDIO_DMA_DESC_NUM          4
#define AUDIO_DMA_FRAME_NUM         160
#define AUDIO_IDLE_OFF_MS           400
#define AUDIO_CMD_QUEUE_LEN         12
#define AUDIO_DEFAULT_VOLUME        2

#define BTN_SAMPLE_PERIOD_US        10000
#define BTN_STABLE_SAMPLES          3
#define BTN_LONG_PRESS_MS           800
#define BTN_IDLE_STOP_SAMPLES       30
#define COMBO_TIME_ACCEL_MS         3000
#define COMBO_STATS_MS              2000

#define SENSOR_PERIOD_MS            50
#define SENSOR_SLEEP_PERIOD_MS      250
#define SENSOR_LIGHT_MS             200
#define SENSOR_ORIENT_MS            200
#define SENSOR_TEMP_MS              2000
#define SENSOR_FLIP_CONFIRM         2

#define INPUT_QUEUE_LEN             24
#define UI_MARGIN_X                 3   /* OLED 左右留白 px，建議 0~3 */
#define UI_MARGIN_Y                 2   /* OLED 上下留白 px，建議 0~2 */
#define UI_FPS                      15
#define UI_TOAST_MS                 1400
#define UI_MENU_TIMEOUT_MS          30000
#define UI_BOOT_SCREEN_MS           2500
#define UI_WALK_MIN_X               18
#define UI_WALK_MAX_X               62
#define UI_SPEED_STEPS              { 1, 10, TIME_ACCEL_FACTOR, TIME_RUSH_SCALE }

#define PET_TICK_MS                 1000
#define TIME_ACCEL_FACTOR           60
#define AUDIO_VOLUME_LEVELS         { 0, 25, 55, 110 }  /* 主音量 關／低／中／高，256 = 原始大小 */
#define TIME_RUSH_SCALE             600     /* 切到這個倍率時播放「時間衝刺」音效 */
#define TIME_RUSH_PCM_VOL           180     /* 本機音檔的音量 0~255 */
#define GAME_ENTER_PCM_VOL          180     /* 進入小遊戲的本機音檔音量 0~255 */
#define DEATH_LOOP_PCM_VOL          220     /* 死亡後循環播放的本機音檔音量 0~255 */
#define TIME_SCALE_MAX              3600
#define SAVE_INTERVAL_S             300
#define STATUS_LOG_PERIOD_MS        5000

#define LOWPOWER_DEFAULT_ON         1
#define LOWPOWER_IDLE_MS            20000
#define LOWPOWER_WAKE_INTERVAL_S    10
#define LOWPOWER_AWAKE_WINDOW_MS    600
#define LOWPOWER_WAKE_SWALLOW_MS    600
#define LOWPOWER_UART_WAKE_EDGES    3

#define TASK_AUDIO_PRIO             10
#define TASK_MOTION_PRIO            8
#define TASK_SENSOR_PRIO            7
#define TASK_UI_PRIO                5
#define TASK_PET_PRIO               4
#define TASK_CONSOLE_PRIO           2

#define TASK_AUDIO_CORE             1
#define TASK_MOTION_CORE            0
#define TASK_SENSOR_CORE            0
#define TASK_UI_CORE                0
#define TASK_PET_CORE               0
#define TASK_CONSOLE_CORE           1

#define TASK_AUDIO_STACK            4096
#define TASK_MOTION_STACK           3072
#define TASK_SENSOR_STACK           3584
#define TASK_UI_STACK               6144
#define TASK_PET_STACK              4096
#define TASK_CONSOLE_STACK          4096

#define PET_EGG_HATCH_S             60
#define PET_BABY_TO_ADULT_S         (3 * 3600)
#define PET_ADULT_TO_ELDER_S        (24 * 3600)
#define PET_ELDER_LIFESPAN_S        (12 * 3600)

#define PET_SATIETY_AWAKE_PER_H     25.0f
#define PET_SATIETY_SLEEP_PER_H     8.0f
#define PET_MOOD_AWAKE_PER_H        10.0f
#define PET_MOOD_DISTRESS_PER_H     12.0f
#define PET_CLEAN_PER_H             6.0f
#define PET_CLEAN_PER_POOP_PER_H    8.0f
#define PET_ENERGY_AWAKE_PER_H      10.0f
#define PET_ENERGY_SLEEP_PER_H      30.0f
#define PET_HEALTH_LOSS_PER_BAD_H   8.0f
#define PET_HEALTH_LOSS_SICK_H      12.0f
#define PET_HEALTH_REGEN_H          4.0f
#define PET_HEALTH_TREAT_H          20.0f

#define PET_LOW_THRESHOLD           20.0f
#define PET_GOOD_THRESHOLD          50.0f
#define PET_AUTO_SLEEP_ENERGY       5.0f
#define PET_SLEEPY_ENERGY           20.0f
#define PET_WAKE_MIN_ENERGY         30.0f

#define PET_MEAL_SATIETY            30.0f
#define PET_MEAL_FULL_LIMIT         90.0f
#define PET_SNACK_MOOD              15.0f
#define PET_SNACK_SATIETY           5.0f
#define PET_SNACK_LIMIT             3
#define PET_FAT_WEIGHT              40
#define PET_BATH_FULL_LIMIT         95.0f
#define PET_POOP_CLEAN_BONUS        15.0f
#define PET_POOP_MAX                4
#define PET_POOP_MIN_S              (90 * 60)
#define PET_POOP_MAX_S              (180 * 60)
#define PET_TREAT_S                 (20 * 60)
#define PET_MEDICINE_HEALTH         10.0f

#define PET_TOUCH_MOOD              4.0f
#define PET_TOUCH_ANNOY_COUNT       5
#define PET_TOUCH_ANNOY_WINDOW_MS   8000
#define PET_SHAKE_LIGHT_MOOD        6.0f
#define PET_SHAKE_LIGHT_ENERGY      3.0f
#define PET_SHAKE_HARD_MOOD         10.0f
#define PET_CLAP_WAKE_MOOD          10.0f
#define PET_FLIP_MOOD               3.0f
#define PET_GAME_ENERGY             8.0f
#define PET_GAME_WIN_MOOD           15.0f
#define PET_GAME_LOSE_MOOD          4.0f
#define PET_GAME_MIN_ENERGY         15.0f
#define PET_GAME_MIN_MOOD           10.0f
#define PET_CUDDLE_WINDOW_MS        15000
#define PET_CUDDLE_BONUS            10.0f

#define PET_SICK_BASE_PERMILLE      1
#define PET_SICK_DIRTY_PERMILLE     20
#define PET_SICK_WEAK_PERMILLE      15
#define PET_SICK_POOP_PERMILLE      10
#define PET_SICK_FAT_PERMILLE       5
#define PET_RANDOM_EVENT_PERMILLE   15
#define PET_DREAM_PERMILLE          20
#define PET_STARVING_CARE_MISS_MIN  15
#define PET_CARE_EVOLVE_THRESHOLD   60
#define PET_DEATH_ZERO_HEALTH_S     (30 * 60)
#define PET_DEATH_SICK_S            (12 * 3600)

#define GAME_GUESS_ROUNDS           5
#define GAME_GUESS_WIN              3
#define GAME_REACT_ROUNDS           3
#define GAME_REACT_WIN_MS           450
#define GAME_REACT_MIN_WAIT_MS      1200
#define GAME_REACT_MAX_WAIT_MS      3500
#define GAME_REACT_TIMEOUT_MS       2000
#define GAME_REACT_MIN_HUMAN_US     80000
#define GAME_GUESS_SHOW_MS          1200
#define GAME_REACT_SHOW_MS          1500
/* MOCHI 跑酷：距離單位 px，速度 px/s */
#define GAME_RUN_FPS                25
#define GAME_RUN_STEP_MS            10
#define GAME_RUN_GOAL_MS            20000
#define GAME_RUN_SPEED_START        55.0f
#define GAME_RUN_SPEED_MAX          180.0f
#define GAME_RUN_ACCEL              2.0f
#define GAME_RUN_JUMP_V             150.0f
#define GAME_RUN_JUMP_CUT_V         75.0f
#define GAME_RUN_GRAVITY            480.0f
#define GAME_RUN_JUMP_BUFFER_MS     120
#define GAME_RUN_GAP_MIN_MS         1000
#define GAME_RUN_GAP_MAX_MS         1900
#define GAME_RUN_TALL_AFTER_MS      8000
#define GAME_RUN_PET_X              12
#define GAME_RUN_SPAWN_X            128.0f
#define GAME_RUN_CRASH_MS           900
#define GAME_RUN_END_GUARD_MS       500
#define GAME_END_SCREEN_MS          3500
