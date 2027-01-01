#include "feedback.h"

#include <stddef.h>
#include "app_shared.h"
#include "audio_task.h"
#include "drivers/vibration.h"
#include "pet/sounds.h"

#define N(x) (sizeof(x) / sizeof((x)[0]))

typedef struct {
    int8_t sfx;
    int8_t music;
    const vib_step_t *vib;
    uint8_t vib_count;
} feedback_def_t;

static const vib_step_t VIB_TAP[] = { { 60, 70 } };
static const vib_step_t VIB_DOUBLE[] = { { 80, 120 }, { 0, 100 }, { 80, 120 } };
static const vib_step_t VIB_HUNGRY[] = { { 70, 150 }, { 0, 120 }, { 70, 150 }, { 0, 120 }, { 100, 300 } };
static const vib_step_t VIB_POOP[] = { { 50, 500 } };
static const vib_step_t VIB_SICK[] = { { 100, 110 }, { 0, 80 }, { 100, 110 }, { 0, 80 }, { 100, 110 }, { 0, 300 }, { 100, 110 }, { 0, 80 }, { 100, 110 } };
static const vib_step_t VIB_ANGRY[] = { { 100, 400 } };
static const vib_step_t VIB_DIZZY[] = { { 40, 100 }, { 60, 100 }, { 80, 100 }, { 100, 200 } };
static const vib_step_t VIB_EVOLVE[] = { { 40, 200 }, { 60, 200 }, { 80, 200 }, { 100, 400 } };
static const vib_step_t VIB_DEATH[] = { { 100, 800 }, { 0, 300 }, { 60, 800 } };
static const vib_step_t VIB_TIME_RUSH[] = { { 50, 60 }, { 0, 300 }, { 60, 60 }, { 0, 200 }, { 70, 60 }, { 0, 120 }, { 80, 60 }, { 0, 60 }, { 100, 500 } };
static const vib_step_t VIB_PURR[] = { { 40, 300 } };

static const feedback_def_t DEFS[FB_COUNT] = {
    [FB_CURSOR] = { SFX_CURSOR, -1, NULL, 0 },
    [FB_OK] = { SFX_OK, -1, VIB_TAP, N(VIB_TAP) },
    [FB_BACK] = { SFX_BACK, -1, NULL, 0 },
    [FB_DENY] = { SFX_DENY, -1, VIB_DOUBLE, N(VIB_DOUBLE) },
    [FB_EAT] = { SFX_EAT, -1, NULL, 0 },
    [FB_HAPPY] = { SFX_HAPPY, -1, VIB_TAP, N(VIB_TAP) },
    [FB_SAD] = { SFX_SAD, -1, NULL, 0 },
    [FB_ANGRY] = { SFX_ANGRY, -1, VIB_ANGRY, N(VIB_ANGRY) },
    [FB_HUNGRY] = { SFX_ALERT, -1, VIB_HUNGRY, N(VIB_HUNGRY) },
    [FB_POOP] = { SFX_POOP, -1, VIB_POOP, N(VIB_POOP) },
    [FB_SICK] = { SFX_SAD, -1, VIB_SICK, N(VIB_SICK) },
    [FB_CLEAN] = { SFX_CLEAN, -1, NULL, 0 },
    [FB_BATH] = { SFX_BATH, -1, NULL, 0 },
    [FB_MEDICINE] = { SFX_MEDICINE, -1, NULL, 0 },
    [FB_DIZZY] = { SFX_DIZZY, -1, VIB_DIZZY, N(VIB_DIZZY) },
    [FB_PLAY] = { SFX_BOING, -1, NULL, 0 },
    [FB_PURR] = { SFX_PURR, -1, VIB_PURR, N(VIB_PURR) },
    [FB_GO] = { SFX_GO, -1, NULL, 0 },
    [FB_RIGHT] = { SFX_RIGHT, -1, VIB_TAP, N(VIB_TAP) },
    [FB_WRONG] = { SFX_WRONG, -1, VIB_DOUBLE, N(VIB_DOUBLE) },
    [FB_CRACK] = { SFX_CRACK, -1, VIB_TAP, N(VIB_TAP) },
    [FB_HATCH] = { -1, MUSIC_HATCH, VIB_DOUBLE, N(VIB_DOUBLE) },
    [FB_EVOLVE] = { -1, MUSIC_EVOLVE, VIB_EVOLVE, N(VIB_EVOLVE) },
    [FB_DEATH] = { -1, MUSIC_DEATH, VIB_DEATH, N(VIB_DEATH) },
    [FB_WIN] = { -1, MUSIC_WIN, VIB_DOUBLE, N(VIB_DOUBLE) },
    [FB_LOSE] = { -1, MUSIC_LOSE, NULL, 0 },
    [FB_DANCE] = { -1, MUSIC_DANCE, NULL, 0 },
    [FB_YAWN] = { SFX_YAWN, -1, NULL, 0 },
    [FB_CARE_MISS] = { SFX_SAD, -1, VIB_HUNGRY, N(VIB_HUNGRY) },
    [FB_CRASH] = { SFX_WRONG, -1, VIB_ANGRY, N(VIB_ANGRY) },
    [FB_TIME_RUSH] = { SFX_TIME_RUSH, -1, VIB_TIME_RUSH, N(VIB_TIME_RUSH) },
    [FB_GAME_ENTER] = { SFX_GAME_ENTER, -1, VIB_TAP, N(VIB_TAP) },
};

void feedback(feedback_t id)
{
    if (id >= FB_COUNT) {
        return;
    }
    const feedback_def_t *d = &DEFS[id];
    if (d->sfx >= 0) {
        audio_play_sfx(d->sfx);
    }
    if (d->music >= 0) {
        audio_play_music(d->music);
    }
    if (d->vib && g_settings.vibrate) {
        vibration_play(d->vib, d->vib_count);
    }
}
