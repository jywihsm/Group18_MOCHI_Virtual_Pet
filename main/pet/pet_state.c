#include "pet_state.h"

#include <string.h>
#include "app_config.h"

static float clampf(float v, float lo, float hi)
{
    return v < lo ? lo : (v > hi ? hi : v);
}

static void add_stat(pet_t *p, pet_stat_t s, float delta)
{
    p->stat[s] = clampf(p->stat[s] + delta, 0.0f, 100.0f);
}

uint32_t pet_rand(pet_t *p)
{
    uint32_t x = p->rng ? p->rng : 0x9E3779B9u;
    x ^= x << 13;
    x ^= x >> 17;
    x ^= x << 5;
    p->rng = x;
    return x;
}

static uint32_t rand_range(pet_t *p, uint32_t lo, uint32_t hi)
{
    if (hi <= lo) {
        return lo;
    }
    return lo + pet_rand(p) % (hi - lo + 1);
}

static bool chance_permille(pet_t *p, uint32_t permille)
{
    return (pet_rand(p) % 1000) < permille;
}

void pet_clear_runtime(pet_t *p)
{
    memset(&p->env, 0, sizeof(p->env));
    memset(p->touch_ms, 0, sizeof(p->touch_ms));
    p->touch_head = 0;
    p->cuddle_until_ms = 0;
}

void pet_init(pet_t *p, uint32_t seed, uint16_t generation)
{
    memset(p, 0, sizeof(*p));
    p->rng = seed ? seed : 0x12345678u;
    p->stage = PET_STAGE_EGG;
    p->form = PET_FORM_NONE;
    p->generation = generation;
    for (int i = 0; i < STAT_COUNT; i++) {
        p->stat[i] = 80.0f;
    }
    p->stat[STAT_HEALTH] = 100.0f;
    p->stat[STAT_CLEAN] = 100.0f;
    p->weight = 5;
    p->next_poop_s = (int32_t)rand_range(p, PET_POOP_MIN_S, PET_POOP_MAX_S);
}

bool pet_is_alive(const pet_t *p)
{
    return p->stage != PET_STAGE_DEAD;
}

bool pet_is_hatched(const pet_t *p)
{
    return p->stage >= PET_STAGE_BABY && p->stage <= PET_STAGE_ELDER;
}

int pet_stat_int(const pet_t *p, pet_stat_t s)
{
    return (int)(p->stat[s] + 0.5f);
}

static void die(pet_t *p, uint8_t cause, uint32_t *ev)
{
    p->stage = PET_STAGE_DEAD;
    p->death = cause;
    p->asleep = 0;
    p->calls = 0;
    *ev |= PET_EVT_BIT(PET_EVT_DIED);
}

static void per_minute(pet_t *p, uint32_t *ev)
{
    bool all_good = true;
    int bad = 0;
    for (int i = 0; i < STAT_COUNT; i++) {
        if (p->stat[i] < PET_GOOD_THRESHOLD) {
            all_good = false;
        }
        if (p->stat[i] < PET_LOW_THRESHOLD) {
            bad++;
        }
    }
    if (all_good && !p->sick) {
        p->care += 1;
    }
    p->care -= bad;
    if (p->sick && p->treat_s == 0) {
        p->care -= 1;
    }
    if (p->poop >= 2) {
        p->care -= 1;
    }
    if (p->care > 999) {
        p->care = 999;
    } else if (p->care < -999) {
        p->care = -999;
    }

    if (p->stat[STAT_SATIETY] < 10.0f) {
        p->starving_min++;
        if (p->starving_min == PET_STARVING_CARE_MISS_MIN) {
            p->care -= 10;
            *ev |= PET_EVT_BIT(PET_EVT_CARE_MISS);
        }
    } else {
        p->starving_min = 0;
    }

    if (p->calls & PET_CALL_HUNGRY) {
        if (++p->hungry_alert_min >= 60) {
            p->hungry_alert_min = 0;
            *ev |= PET_EVT_BIT(PET_EVT_HUNGRY);
        }
    } else {
        p->hungry_alert_min = 0;
    }

    if (p->snack_recent > 0 && ++p->snack_decay_min >= 30) {
        p->snack_decay_min = 0;
        p->snack_recent--;
    }

    if (!p->sick && p->treat_s == 0) {
        uint32_t risk = PET_SICK_BASE_PERMILLE;
        if (p->stat[STAT_CLEAN] < 30.0f) {
            risk += PET_SICK_DIRTY_PERMILLE;
        }
        if (p->stat[STAT_HEALTH] < 40.0f) {
            risk += PET_SICK_WEAK_PERMILLE;
        }
        if (p->poop >= 3) {
            risk += PET_SICK_POOP_PERMILLE;
        }
        if (p->weight > PET_FAT_WEIGHT) {
            risk += PET_SICK_FAT_PERMILLE;
        }
        if (chance_permille(p, risk)) {
            p->sick = 1;
            p->sick_s = 0;
            *ev |= PET_EVT_BIT(PET_EVT_GOT_SICK);
        }
    }

    if (p->asleep) {
        if (chance_permille(p, PET_DREAM_PERMILLE)) {
            *ev |= PET_EVT_BIT(PET_EVT_DREAM);
        }
    } else if (!p->sick && chance_permille(p, PET_RANDOM_EVENT_PERMILLE)) {
        if (p->stat[STAT_MOOD] >= PET_GOOD_THRESHOLD && p->stat[STAT_ENERGY] >= 30.0f) {
            *ev |= PET_EVT_BIT(PET_EVT_DANCE);
        } else {
            *ev |= PET_EVT_BIT(PET_EVT_CUDDLE);
        }
    }
}

static void update_calls(pet_t *p, uint32_t *ev)
{
    uint8_t old = p->calls;
    uint8_t c = 0;
    if (p->stat[STAT_SATIETY] < PET_LOW_THRESHOLD) {
        c |= PET_CALL_HUNGRY;
    }
    if (p->poop > 0) {
        c |= PET_CALL_POOP;
    }
    if (p->sick) {
        c |= PET_CALL_SICK;
    }
    if (!p->asleep && p->stat[STAT_ENERGY] < PET_SLEEPY_ENERGY) {
        c |= PET_CALL_SLEEPY;
    }
    if (p->stat[STAT_CLEAN] < PET_LOW_THRESHOLD) {
        c |= PET_CALL_DIRTY;
    }
    if (p->stat[STAT_MOOD] < PET_LOW_THRESHOLD) {
        c |= PET_CALL_SAD;
    }
    if ((c & PET_CALL_HUNGRY) && !(old & PET_CALL_HUNGRY)) {
        *ev |= PET_EVT_BIT(PET_EVT_HUNGRY);
    }
    if ((c & PET_CALL_SLEEPY) && !(old & PET_CALL_SLEEPY)) {
        *ev |= PET_EVT_BIT(PET_EVT_SLEEPY);
    }
    p->calls = c;
}

static void step(pet_t *p, uint32_t dt, uint32_t *ev)
{
    if (p->stage == PET_STAGE_DEAD) {
        return;
    }
    if (p->stage == PET_STAGE_EGG) {
        p->stage_s += dt;
        if (p->stage_s >= PET_EGG_HATCH_S) {
            p->stage = PET_STAGE_BABY;
            p->stage_s = 0;
            p->age_s = 0;
            p->stat[STAT_SATIETY] = 60.0f;
            p->stat[STAT_MOOD] = 80.0f;
            p->stat[STAT_ENERGY] = 90.0f;
            *ev |= PET_EVT_BIT(PET_EVT_HATCHED);
        }
        return;
    }

    p->age_s += dt;
    p->stage_s += dt;
    float h = (float)dt / 3600.0f;
    bool awake = !p->asleep;

    float sat_rate = awake ? PET_SATIETY_AWAKE_PER_H : PET_SATIETY_SLEEP_PER_H;
    if (p->sick) {
        sat_rate *= 1.2f;
    }
    add_stat(p, STAT_SATIETY, -sat_rate * h);

    if (awake) {
        add_stat(p, STAT_MOOD, -PET_MOOD_AWAKE_PER_H * h);
        bool distress = p->stat[STAT_SATIETY] < PET_LOW_THRESHOLD || p->stat[STAT_CLEAN] < PET_LOW_THRESHOLD ||
                        p->sick || p->env.climate != CLIMATE_OK || p->env.upside_down;
        if (distress) {
            add_stat(p, STAT_MOOD, -PET_MOOD_DISTRESS_PER_H * h);
        }
        add_stat(p, STAT_ENERGY, -PET_ENERGY_AWAKE_PER_H * h);
    } else {
        add_stat(p, STAT_ENERGY, PET_ENERGY_SLEEP_PER_H * h);
    }
    add_stat(p, STAT_CLEAN, -(PET_CLEAN_PER_H + PET_CLEAN_PER_POOP_PER_H * p->poop) * h);

    int bad = 0;
    if (p->stat[STAT_SATIETY] < PET_LOW_THRESHOLD) {
        bad++;
    }
    if (p->stat[STAT_CLEAN] < PET_LOW_THRESHOLD) {
        bad++;
    }
    if (p->stat[STAT_ENERGY] < 10.0f) {
        bad++;
    }
    if (p->weight > PET_FAT_WEIGHT) {
        bad++;
    }
    add_stat(p, STAT_HEALTH, -PET_HEALTH_LOSS_PER_BAD_H * bad * h);
    if (p->sick && p->treat_s == 0) {
        add_stat(p, STAT_HEALTH, -PET_HEALTH_LOSS_SICK_H * h);
    }
    if (p->treat_s > 0) {
        add_stat(p, STAT_HEALTH, PET_HEALTH_TREAT_H * h);
        p->treat_s = p->treat_s > dt ? p->treat_s - dt : 0;
        if (p->treat_s == 0) {
            *ev |= PET_EVT_BIT(PET_EVT_CURED);
        }
    } else if (bad == 0 && !p->sick) {
        add_stat(p, STAT_HEALTH, PET_HEALTH_REGEN_H * h);
    }

    if (awake) {
        p->next_poop_s -= (int32_t)dt;
        if (p->next_poop_s <= 0) {
            p->next_poop_s = (int32_t)rand_range(p, PET_POOP_MIN_S, PET_POOP_MAX_S);
            if (p->poop < PET_POOP_MAX) {
                p->poop++;
                *ev |= PET_EVT_BIT(PET_EVT_POOPED);
            }
        }
    }

    if (p->asleep && p->stat[STAT_ENERGY] >= 100.0f && !p->env.dark) {
        p->asleep = 0;
        *ev |= PET_EVT_BIT(PET_EVT_WOKE_UP);
    } else if (!p->asleep && p->stat[STAT_ENERGY] <= PET_AUTO_SLEEP_ENERGY) {
        p->asleep = 1;
        *ev |= PET_EVT_BIT(PET_EVT_FELL_ASLEEP);
    }

    if (p->sick) {
        p->sick_s += dt;
    }

    p->minute_acc += dt;
    while (p->minute_acc >= 60) {
        p->minute_acc -= 60;
        per_minute(p, ev);
    }
    update_calls(p, ev);

    if (p->stat[STAT_HEALTH] <= 0.0f) {
        p->zero_health_s += dt;
        if (p->zero_health_s >= PET_DEATH_ZERO_HEALTH_S) {
            die(p, p->sick ? DEATH_SICKNESS : DEATH_NEGLECT, ev);
            return;
        }
    } else {
        p->zero_health_s = 0;
    }
    if (p->sick && p->treat_s == 0 && p->sick_s >= PET_DEATH_SICK_S) {
        die(p, DEATH_SICKNESS, ev);
        return;
    }

    if (p->stage == PET_STAGE_BABY && p->stage_s >= PET_BABY_TO_ADULT_S) {
        p->stage = PET_STAGE_ADULT;
        p->stage_s = 0;
        p->form = (p->care >= PET_CARE_EVOLVE_THRESHOLD) ? PET_FORM_SUNNY : PET_FORM_GRUMPY;
        p->weight += 10;
        *ev |= PET_EVT_BIT(PET_EVT_EVOLVED);
    } else if (p->stage == PET_STAGE_ADULT && p->stage_s >= PET_ADULT_TO_ELDER_S) {
        p->stage = PET_STAGE_ELDER;
        p->stage_s = 0;
        *ev |= PET_EVT_BIT(PET_EVT_AGED);
    } else if (p->stage == PET_STAGE_ELDER) {
        uint32_t life = PET_ELDER_LIFESPAN_S;
        if (p->care > 0) {
            life += (uint32_t)p->care * 60u;
        }
        if (p->stage_s >= life) {
            die(p, DEATH_OLD_AGE, ev);
        }
    }
}

uint32_t pet_update(pet_t *p, uint32_t dt_s)
{
    uint32_t ev = 0;
    while (dt_s > 0 && p->stage != PET_STAGE_DEAD) {
        uint32_t d = dt_s > 30 ? 30 : dt_s;
        step(p, d, &ev);
        dt_s -= d;
    }
    return ev;
}

pet_result_t pet_feed_meal(pet_t *p)
{
    if (!pet_is_hatched(p)) {
        return PET_UNAVAILABLE;
    }
    if (p->asleep) {
        return PET_ASLEEP;
    }
    if (p->stat[STAT_SATIETY] >= PET_MEAL_FULL_LIMIT) {
        add_stat(p, STAT_MOOD, -2.0f);
        return PET_REFUSED;
    }
    add_stat(p, STAT_SATIETY, p->sick ? PET_MEAL_SATIETY / 2 : PET_MEAL_SATIETY);
    add_stat(p, STAT_HEALTH, 1.0f);
    p->weight += 1;
    p->starving_min = 0;
    return PET_OK;
}

pet_result_t pet_feed_snack(pet_t *p)
{
    if (!pet_is_hatched(p)) {
        return PET_UNAVAILABLE;
    }
    if (p->asleep) {
        return PET_ASLEEP;
    }
    if (p->stat[STAT_SATIETY] >= 99.0f) {
        return PET_REFUSED;
    }
    add_stat(p, STAT_MOOD, PET_SNACK_MOOD);
    add_stat(p, STAT_SATIETY, PET_SNACK_SATIETY);
    p->weight += 2;
    if (p->snack_recent < 255) {
        p->snack_recent++;
    }
    p->snack_decay_min = 0;
    if (p->snack_recent > PET_SNACK_LIMIT) {
        p->weight += 2;
        add_stat(p, STAT_HEALTH, -3.0f);
    }
    return PET_OK;
}

pet_result_t pet_clean_poop(pet_t *p)
{
    if (!pet_is_hatched(p)) {
        return PET_UNAVAILABLE;
    }
    if (p->poop == 0) {
        return PET_NOT_NEEDED;
    }
    p->poop = 0;
    add_stat(p, STAT_CLEAN, PET_POOP_CLEAN_BONUS);
    p->calls &= (uint8_t)~PET_CALL_POOP;
    return PET_OK;
}

pet_result_t pet_bath(pet_t *p)
{
    if (!pet_is_hatched(p)) {
        return PET_UNAVAILABLE;
    }
    if (p->asleep) {
        return PET_ASLEEP;
    }
    if (p->stat[STAT_CLEAN] >= PET_BATH_FULL_LIMIT) {
        return PET_NOT_NEEDED;
    }
    p->stat[STAT_CLEAN] = 100.0f;
    add_stat(p, STAT_MOOD, 3.0f);
    p->calls &= (uint8_t)~PET_CALL_DIRTY;
    return PET_OK;
}

pet_result_t pet_give_medicine(pet_t *p)
{
    if (!pet_is_hatched(p)) {
        return PET_UNAVAILABLE;
    }
    if (!p->sick) {
        add_stat(p, STAT_MOOD, -5.0f);
        return PET_NOT_NEEDED;
    }
    p->sick = 0;
    p->sick_s = 0;
    p->treat_s = PET_TREAT_S;
    add_stat(p, STAT_HEALTH, PET_MEDICINE_HEALTH);
    p->calls &= (uint8_t)~PET_CALL_SICK;
    return PET_OK;
}

pet_result_t pet_can_play(const pet_t *p)
{
    if (!pet_is_hatched(p)) {
        return PET_UNAVAILABLE;
    }
    if (p->asleep) {
        return PET_ASLEEP;
    }
    if (p->treat_s > 0 || p->sick) {
        return PET_TREATING;
    }
    if (p->stat[STAT_ENERGY] < PET_GAME_MIN_ENERGY) {
        return PET_TIRED;
    }
    if (p->stat[STAT_MOOD] < PET_GAME_MIN_MOOD) {
        return PET_MOODY;
    }
    return PET_OK;
}

void pet_game_result(pet_t *p, bool won)
{
    add_stat(p, STAT_ENERGY, -PET_GAME_ENERGY);
    add_stat(p, STAT_MOOD, won ? PET_GAME_WIN_MOOD : PET_GAME_LOSE_MOOD);
    if (p->weight > 1) {
        p->weight -= 1;
    }
    if (won) {
        p->care += 1;
    }
}

pet_result_t pet_touch(pet_t *p, uint32_t now_ms)
{
    if (p->stage == PET_STAGE_DEAD) {
        return PET_UNAVAILABLE;
    }
    if (p->stage == PET_STAGE_EGG) {
        return PET_WOBBLE;
    }
    if (p->asleep) {
        return PET_ASLEEP;
    }
    p->touch_ms[p->touch_head] = now_ms ? now_ms : 1;
    p->touch_head = (uint8_t)((p->touch_head + 1) % PET_TOUCH_HISTORY);
    int recent = 0;
    for (int i = 0; i < PET_TOUCH_HISTORY; i++) {
        if (p->touch_ms[i] && now_ms - p->touch_ms[i] <= PET_TOUCH_ANNOY_WINDOW_MS) {
            recent++;
        }
    }
    if (recent >= PET_TOUCH_ANNOY_COUNT) {
        add_stat(p, STAT_MOOD, -5.0f);
        return PET_ANNOYED;
    }
    add_stat(p, STAT_MOOD, PET_TOUCH_MOOD);
    if (p->cuddle_until_ms && (int32_t)(p->cuddle_until_ms - now_ms) > 0) {
        p->cuddle_until_ms = 0;
        add_stat(p, STAT_MOOD, PET_CUDDLE_BONUS);
        p->care += 2;
        return PET_LOVED;
    }
    return PET_OK;
}

pet_result_t pet_shake(pet_t *p, bool hard)
{
    if (p->stage == PET_STAGE_DEAD) {
        return PET_UNAVAILABLE;
    }
    if (p->stage == PET_STAGE_EGG) {
        return PET_WOBBLE;
    }
    if (p->asleep) {
        p->asleep = 0;
        add_stat(p, STAT_MOOD, -PET_CLAP_WAKE_MOOD);
        return PET_WOKE_ANGRY;
    }
    if (hard) {
        add_stat(p, STAT_MOOD, -PET_SHAKE_HARD_MOOD);
        add_stat(p, STAT_HEALTH, -1.0f);
        return PET_DIZZY;
    }
    if (p->stat[STAT_ENERGY] < 10.0f) {
        return PET_TIRED;
    }
    add_stat(p, STAT_MOOD, PET_SHAKE_LIGHT_MOOD);
    add_stat(p, STAT_ENERGY, -PET_SHAKE_LIGHT_ENERGY);
    return PET_PLAYED;
}

pet_result_t pet_clap(pet_t *p)
{
    if (p->stage == PET_STAGE_DEAD) {
        return PET_UNAVAILABLE;
    }
    if (p->stage == PET_STAGE_EGG) {
        return PET_WOBBLE;
    }
    if (p->asleep) {
        p->asleep = 0;
        add_stat(p, STAT_MOOD, -PET_CLAP_WAKE_MOOD);
        return PET_WOKE_ANGRY;
    }
    add_stat(p, STAT_MOOD, 1.0f);
    return PET_SURPRISED;
}

pet_result_t pet_lights(pet_t *p, bool dark)
{
    p->env.dark = dark ? 1 : 0;
    if (!pet_is_hatched(p)) {
        return PET_UNAVAILABLE;
    }
    if (dark) {
        if (p->asleep) {
            return PET_NOT_NEEDED;
        }
        p->asleep = 1;
        p->calls &= (uint8_t)~PET_CALL_SLEEPY;
        return PET_FELL_ASLEEP;
    }
    if (!p->asleep) {
        return PET_NOT_NEEDED;
    }
    if (p->stat[STAT_ENERGY] < PET_WAKE_MIN_ENERGY) {
        return PET_TIRED;
    }
    p->asleep = 0;
    return PET_WOKE_UP;
}

pet_result_t pet_set_flipped(pet_t *p, bool upside_down)
{
    bool was = p->env.upside_down;
    p->env.upside_down = upside_down ? 1 : 0;
    if (!pet_is_hatched(p) || p->asleep || was == upside_down) {
        return PET_NOT_NEEDED;
    }
    if (upside_down) {
        add_stat(p, STAT_MOOD, -PET_FLIP_MOOD);
        return PET_PROTEST;
    }
    return PET_OK;
}

void pet_set_climate(pet_t *p, uint8_t climate, float temp_c, bool valid)
{
    p->env.climate = climate;
    p->env.temp_c = temp_c;
    p->env.temp_valid = valid ? 1 : 0;
}

void pet_start_cuddle(pet_t *p, uint32_t until_ms)
{
    p->cuddle_until_ms = until_ms ? until_ms : 1;
}

void pet_force_evolve(pet_t *p)
{
    switch (p->stage) {
    case PET_STAGE_EGG:
        p->stage_s = PET_EGG_HATCH_S;
        break;
    case PET_STAGE_BABY:
        p->stage_s = PET_BABY_TO_ADULT_S;
        break;
    case PET_STAGE_ADULT:
        p->stage_s = PET_ADULT_TO_ELDER_S;
        break;
    default:
        break;
    }
}

void pet_force_sick(pet_t *p)
{
    if (pet_is_hatched(p)) {
        p->sick = 1;
        p->sick_s = 0;
        p->treat_s = 0;
    }
}

const char *pet_stage_name(uint8_t stage)
{
    static const char *names[] = { "EGG", "BABY", "ADULT", "ELDER", "DEAD" };
    return stage <= PET_STAGE_DEAD ? names[stage] : "?";
}

const char *pet_form_name(uint8_t form)
{
    static const char *names[] = { "-", "SUNNY", "GRUMPY" };
    return form <= PET_FORM_GRUMPY ? names[form] : "?";
}

const char *pet_death_name(uint8_t death)
{
    static const char *names[] = { "-", "OLD AGE", "SICKNESS", "NEGLECT" };
    return death <= DEATH_NEGLECT ? names[death] : "?";
}

const char *pet_event_name(pet_event_t e)
{
    static const char *names[PET_EVT_COUNT] = {
        "HATCHED", "EVOLVED", "AGED", "DIED", "GOT_SICK", "CURED", "POOPED", "HUNGRY",
        "SLEEPY", "FELL_ASLEEP", "WOKE_UP", "CUDDLE", "DANCE", "DREAM", "CARE_MISS",
    };
    return e < PET_EVT_COUNT ? names[e] : "?";
}

const char *pet_result_name(pet_result_t r)
{
    static const char *names[PET_RESULT_COUNT] = {
        "OK", "UNAVAILABLE", "ASLEEP", "REFUSED", "NOT_NEEDED", "TREATING", "TIRED", "MOODY", "ANNOYED",
        "DIZZY", "WOKE_ANGRY", "SURPRISED", "PLAYED", "PROTEST", "WOBBLE", "LOVED", "FELL_ASLEEP", "WOKE_UP",
    };
    return r < PET_RESULT_COUNT ? names[r] : "?";
}

const char *pet_stat_name(pet_stat_t s)
{
    static const char *names[STAT_COUNT] = { "FULL", "MOOD", "CLEAN", "ENERGY", "HEALTH" };
    return s < STAT_COUNT ? names[s] : "?";
}
