#include "run_game.h"

#include <string.h>
#include "app_config.h"

/* 判定框比圖案小一圈，擦邊不算撞到 */
#define PET_HIT_L 4
#define PET_HIT_R 12
#define OBS_INSET 1

static const uint8_t OBS_SIZE[RUN_OBS_COUNT][2] = {
    [RUN_OBS_STONE] = { 8, 6 },
    [RUN_OBS_POOP] = { 10, 8 },
    [RUN_OBS_TALL] = { 8, 11 },
};

int run_obstacle_w(uint8_t kind)
{
    return kind < RUN_OBS_COUNT ? OBS_SIZE[kind][0] : 0;
}

int run_obstacle_h(uint8_t kind)
{
    return kind < RUN_OBS_COUNT ? OBS_SIZE[kind][1] : 0;
}

static uint32_t rnd(run_game_t *g, uint32_t n)
{
    g->rng ^= g->rng << 13;
    g->rng ^= g->rng >> 17;
    g->rng ^= g->rng << 5;
    return g->rng % n;
}

void run_game_init(run_game_t *g, uint32_t seed)
{
    memset(g, 0, sizeof(*g));
    g->rng = seed ? seed : 1;
    g->speed = GAME_RUN_SPEED_START;
    g->next_spawn = GAME_RUN_SPEED_START; /* 開始後先空跑約 1 秒 */
}

void run_game_press(run_game_t *g)
{
    /* 落地前一點點先按也算數，落地瞬間就會起跳 */
    g->jump_buffer_ms = GAME_RUN_JUMP_BUFFER_MS;
}

static void spawn(run_game_t *g)
{
    for (int i = 0; i < RUN_MAX_OBSTACLES; i++) {
        run_obstacle_t *o = &g->obs[i];
        if (o->active) {
            continue;
        }
        uint32_t kinds = g->elapsed_ms >= GAME_RUN_TALL_AFTER_MS ? RUN_OBS_COUNT : RUN_OBS_TALL;
        o->kind = (uint8_t)rnd(g, kinds);
        o->x = GAME_RUN_SPAWN_X;
        o->active = 1;
        break;
    }
    /* 間隔以時間計算，速度變快時距離自動拉長，永遠來得及落地再跳 */
    uint32_t gap_ms = GAME_RUN_GAP_MIN_MS + rnd(g, GAME_RUN_GAP_MAX_MS - GAME_RUN_GAP_MIN_MS);
    g->next_spawn = g->speed * (float)gap_ms / 1000.0f;
}

static bool hits(const run_game_t *g, const run_obstacle_t *o)
{
    float left = o->x + OBS_INSET;
    float right = o->x + run_obstacle_w(o->kind) - OBS_INSET;
    return right > GAME_RUN_PET_X + PET_HIT_L && left < GAME_RUN_PET_X + PET_HIT_R &&
           g->height < (float)(run_obstacle_h(o->kind) - OBS_INSET);
}

static uint32_t step(run_game_t *g, bool held)
{
    const float dt = GAME_RUN_STEP_MS / 1000.0f;
    uint32_t ev = 0;
    uint32_t before = g->elapsed_ms;
    g->elapsed_ms += GAME_RUN_STEP_MS;
    if (before < GAME_RUN_GOAL_MS && g->elapsed_ms >= GAME_RUN_GOAL_MS) {
        ev |= RUN_EV_GOAL;
    }
    if (g->speed < GAME_RUN_SPEED_MAX) {
        g->speed += GAME_RUN_ACCEL * dt;
    }

    if (!g->in_air && g->jump_buffer_ms > 0) {
        g->in_air = 1;
        g->vy = GAME_RUN_JUMP_V;
        g->jump_buffer_ms = 0;
        ev |= RUN_EV_JUMP;
    }
    g->jump_buffer_ms = g->jump_buffer_ms > GAME_RUN_STEP_MS ? g->jump_buffer_ms - GAME_RUN_STEP_MS : 0;
    if (g->in_air) {
        if (!held && g->vy > GAME_RUN_JUMP_CUT_V) {
            g->vy = GAME_RUN_JUMP_CUT_V; /* 提早放開就跳得比較低 */
        }
        g->height += g->vy * dt;
        g->vy -= GAME_RUN_GRAVITY * dt;
        if (g->height <= 0.0f && g->vy < 0.0f) {
            g->height = 0.0f;
            g->vy = 0.0f;
            g->in_air = 0;
        }
    }

    float dx = g->speed * dt;
    g->distance += dx;
    for (int i = 0; i < RUN_MAX_OBSTACLES; i++) {
        run_obstacle_t *o = &g->obs[i];
        if (!o->active) {
            continue;
        }
        o->x -= dx;
        if (o->x + run_obstacle_w(o->kind) < 0.0f) {
            o->active = 0;
        } else if (hits(g, o)) {
            g->crashed = 1;
            ev |= RUN_EV_CRASH;
        }
    }
    g->next_spawn -= dx;
    if (g->next_spawn <= 0.0f) {
        spawn(g);
    }
    return ev;
}

uint32_t run_game_update(run_game_t *g, uint32_t dt_ms, bool jump_held)
{
    uint32_t ev = 0;
    g->step_acc_ms += dt_ms;
    while (g->step_acc_ms >= GAME_RUN_STEP_MS && !g->crashed) {
        g->step_acc_ms -= GAME_RUN_STEP_MS;
        ev |= step(g, jump_held);
    }
    return ev;
}
