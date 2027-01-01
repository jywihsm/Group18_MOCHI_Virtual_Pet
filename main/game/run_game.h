#pragma once

#include <stdbool.h>
#include <stdint.h>

/* MOCHI 跑酷的規則：純 C，不碰硬體，可在 PC 上編譯測試。
 * 座標單位為像素；height 是腳離地面的高度，往上為正。 */

#define RUN_MAX_OBSTACLES 4
#define RUN_PET_W         16
#define RUN_PET_H         16

typedef enum {
    RUN_OBS_STONE = 0,
    RUN_OBS_POOP,
    RUN_OBS_TALL,
    RUN_OBS_COUNT,
} run_obstacle_kind_t;

enum {
    RUN_EV_JUMP = 1 << 0,
    RUN_EV_GOAL = 1 << 1,
    RUN_EV_CRASH = 1 << 2,
};

typedef struct {
    float x;
    uint8_t kind;
    uint8_t active;
} run_obstacle_t;

typedef struct {
    float height;
    float vy;
    float speed;
    float distance;
    float next_spawn;
    uint32_t elapsed_ms;
    uint32_t step_acc_ms;
    uint32_t rng;
    uint16_t jump_buffer_ms;
    uint8_t in_air;
    uint8_t crashed;
    run_obstacle_t obs[RUN_MAX_OBSTACLES];
} run_game_t;

void run_game_init(run_game_t *g, uint32_t seed);
void run_game_press(run_game_t *g);
/* 前進 dt_ms；內部切成固定步長，所以結果不受畫面更新率影響。回傳 RUN_EV_* */
uint32_t run_game_update(run_game_t *g, uint32_t dt_ms, bool jump_held);
int run_obstacle_w(uint8_t kind);
int run_obstacle_h(uint8_t kind);
