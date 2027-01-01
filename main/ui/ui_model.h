#pragma once

#include <stdbool.h>
#include <stdint.h>
#include "game/run_game.h"
#include "pet/pet_state.h"
#include "tasks/sensor_types.h"

typedef enum {
    SCR_BOOT = 0,
    SCR_HOME,
    SCR_MENU,
    SCR_FEED,
    SCR_GAME_SELECT,
    SCR_GAME_GUESS,
    SCR_GAME_REACT,
    SCR_GAME_RUN,
    SCR_STATUS,
    SCR_SETTINGS,
    SCR_CONFIRM_RESET,
    SCR_COUNT,
} screen_t;

typedef enum {
    MENU_FEED = 0,
    MENU_CLEAN,
    MENU_BATH,
    MENU_DOCTOR,
    MENU_GAME,
    MENU_STATUS,
    MENU_LIGHT,
    MENU_SETTINGS,
    MENU_COUNT,
} menu_item_t;

typedef enum {
    GAME_GUESS = 0,
    GAME_REACT,
    GAME_RUN,
    GAME_COUNT,
} game_item_t;

typedef enum {
    SET_VOLUME = 0,
    SET_BGM,
    SET_VIBRATE,
    SET_SPEED,
    SET_LOWPOWER,
    SET_NEW_EGG,
    SET_COUNT,
} setting_item_t;

typedef enum {
    ANIM_NONE = 0,
    ANIM_EAT_MEAL,
    ANIM_EAT_SNACK,
    ANIM_REFUSE,
    ANIM_CLEAN,
    ANIM_BATH,
    ANIM_MEDICINE,
    ANIM_HAPPY,
    ANIM_LOVE,
    ANIM_ANNOYED,
    ANIM_DIZZY,
    ANIM_ANGRY,
    ANIM_SURPRISED,
    ANIM_PROTEST,
    ANIM_HATCH,
    ANIM_EVOLVE,
    ANIM_DIE,
    ANIM_DANCE,
    ANIM_CUDDLE,
    ANIM_DREAM,
    ANIM_WOBBLE,
    ANIM_YAWN,
    ANIM_WAKE,
    ANIM_PLAY,
    ANIM_SAD,
    ANIM_COUNT,
} anim_t;

typedef enum {
    GAME_PHASE_ASK = 0,
    GAME_PHASE_WAIT,
    GAME_PHASE_GO,
    GAME_PHASE_SHOW,
    GAME_PHASE_END,
} game_phase_t;

typedef struct {
    uint8_t phase;
    uint8_t round;
    uint8_t wins;
    uint8_t choice;
    uint8_t answer;
    uint8_t fouls;
    uint8_t last_ok;
    uint8_t won;
    uint32_t phase_start_ms;
    uint32_t go_at_ms;
    uint32_t go_shown_us;
    uint32_t last_ms;
    uint32_t total_ms;
    uint32_t best_ms;
    uint8_t new_best;
    run_game_t run;
} game_state_t;

typedef struct {
    char line[8][22];
    uint8_t count;
} boot_report_t;

typedef struct {
    screen_t screen;
    screen_t return_screen;
    uint8_t menu_index;
    uint8_t sub_index;
    uint8_t status_page;
    uint8_t settings_index;
    anim_t anim;
    uint32_t anim_start_ms;
    uint32_t anim_dur_ms;
    uint8_t anim_from_stage;
    uint8_t anim_from_form;
    char toast[22];
    uint32_t toast_until_ms;
    uint32_t now_ms;
    uint32_t frame;
    int pet_x;
    int walk_dir;
    uint32_t walk_pause_until_ms;
    uint8_t volume;
    uint8_t bgm;
    uint8_t vibrate;
    uint8_t lowpower;
    uint16_t time_scale;
    uint8_t combo_pct;
    uint8_t display_dim;
    pet_t pet;
    sensor_snapshot_t sensors;
    game_state_t game;
    boot_report_t boot;
} ui_model_t;

const char *ui_menu_label(uint8_t item);
