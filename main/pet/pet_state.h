#pragma once

#include <stdbool.h>
#include <stdint.h>

typedef enum {
    PET_STAGE_EGG = 0,
    PET_STAGE_BABY,
    PET_STAGE_ADULT,
    PET_STAGE_ELDER,
    PET_STAGE_DEAD,
} pet_stage_t;

typedef enum {
    PET_FORM_NONE = 0,
    PET_FORM_SUNNY,
    PET_FORM_GRUMPY,
} pet_form_t;

typedef enum {
    STAT_SATIETY = 0,
    STAT_MOOD,
    STAT_CLEAN,
    STAT_ENERGY,
    STAT_HEALTH,
    STAT_COUNT,
} pet_stat_t;

typedef enum {
    DEATH_NONE = 0,
    DEATH_OLD_AGE,
    DEATH_SICKNESS,
    DEATH_NEGLECT,
} pet_death_t;

typedef enum {
    CLIMATE_OK = 0,
    CLIMATE_COLD,
    CLIMATE_HOT,
} pet_climate_t;

enum {
    PET_CALL_HUNGRY = 1 << 0,
    PET_CALL_POOP = 1 << 1,
    PET_CALL_SICK = 1 << 2,
    PET_CALL_SLEEPY = 1 << 3,
    PET_CALL_DIRTY = 1 << 4,
    PET_CALL_SAD = 1 << 5,
};

typedef enum {
    PET_EVT_HATCHED = 0,
    PET_EVT_EVOLVED,
    PET_EVT_AGED,
    PET_EVT_DIED,
    PET_EVT_GOT_SICK,
    PET_EVT_CURED,
    PET_EVT_POOPED,
    PET_EVT_HUNGRY,
    PET_EVT_SLEEPY,
    PET_EVT_FELL_ASLEEP,
    PET_EVT_WOKE_UP,
    PET_EVT_CUDDLE,
    PET_EVT_DANCE,
    PET_EVT_DREAM,
    PET_EVT_CARE_MISS,
    PET_EVT_COUNT,
} pet_event_t;

#define PET_EVT_BIT(e) (1u << (e))

typedef enum {
    PET_OK = 0,
    PET_UNAVAILABLE,
    PET_ASLEEP,
    PET_REFUSED,
    PET_NOT_NEEDED,
    PET_TREATING,
    PET_TIRED,
    PET_MOODY,
    PET_ANNOYED,
    PET_DIZZY,
    PET_WOKE_ANGRY,
    PET_SURPRISED,
    PET_PLAYED,
    PET_PROTEST,
    PET_WOBBLE,
    PET_LOVED,
    PET_FELL_ASLEEP,
    PET_WOKE_UP,
    PET_RESULT_COUNT,
} pet_result_t;

#define PET_TOUCH_HISTORY 8

typedef struct {
    float temp_c;
    uint8_t temp_valid;
    uint8_t dark;
    uint8_t upside_down;
    uint8_t climate;
} pet_env_t;

typedef struct {
    uint8_t stage;
    uint8_t form;
    uint8_t asleep;
    uint8_t sick;
    uint8_t poop;
    uint8_t death;
    uint8_t calls;
    uint8_t snack_recent;
    float stat[STAT_COUNT];
    uint32_t age_s;
    uint32_t stage_s;
    uint32_t sick_s;
    uint32_t zero_health_s;
    uint32_t treat_s;
    int32_t next_poop_s;
    uint32_t minute_acc;
    uint32_t starving_min;
    uint32_t hungry_alert_min;
    uint32_t snack_decay_min;
    int32_t care;
    uint16_t weight;
    uint16_t generation;
    uint32_t rng;
    pet_env_t env;
    uint32_t touch_ms[PET_TOUCH_HISTORY];
    uint8_t touch_head;
    uint32_t cuddle_until_ms;
} pet_t;

void pet_init(pet_t *p, uint32_t seed, uint16_t generation);
void pet_clear_runtime(pet_t *p);
uint32_t pet_update(pet_t *p, uint32_t dt_s);
uint32_t pet_rand(pet_t *p);

pet_result_t pet_feed_meal(pet_t *p);
pet_result_t pet_feed_snack(pet_t *p);
pet_result_t pet_clean_poop(pet_t *p);
pet_result_t pet_bath(pet_t *p);
pet_result_t pet_give_medicine(pet_t *p);
pet_result_t pet_can_play(const pet_t *p);
void pet_game_result(pet_t *p, bool won);
pet_result_t pet_touch(pet_t *p, uint32_t now_ms);
pet_result_t pet_shake(pet_t *p, bool hard);
pet_result_t pet_clap(pet_t *p);
pet_result_t pet_lights(pet_t *p, bool dark);
pet_result_t pet_set_flipped(pet_t *p, bool upside_down);
void pet_set_climate(pet_t *p, uint8_t climate, float temp_c, bool valid);
void pet_start_cuddle(pet_t *p, uint32_t until_ms);
void pet_force_evolve(pet_t *p);
void pet_force_sick(pet_t *p);

bool pet_is_alive(const pet_t *p);
bool pet_is_hatched(const pet_t *p);
int pet_stat_int(const pet_t *p, pet_stat_t s);

const char *pet_stage_name(uint8_t stage);
const char *pet_form_name(uint8_t form);
const char *pet_death_name(uint8_t death);
const char *pet_event_name(pet_event_t e);
const char *pet_result_name(pet_result_t r);
const char *pet_stat_name(pet_stat_t s);
