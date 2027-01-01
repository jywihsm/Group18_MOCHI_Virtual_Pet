#pragma once

#include <stdint.h>

typedef enum {
    WAVE_SQUARE50 = 0,
    WAVE_SQUARE25,
    WAVE_TRIANGLE,
    WAVE_SINE,
    WAVE_NOISE,
} wave_t;

typedef struct {
    uint16_t f0;
    uint16_t f1;
    uint16_t ms;
    uint8_t wave;
    uint8_t vol;
} tone_seg_t;

typedef struct {
    const tone_seg_t *segs;
    uint8_t nsegs;
    const int16_t *pcm;
    uint32_t pcm_len;
    uint8_t pcm_vol;
    const uint8_t *adpcm;   /* 非 NULL = 長音檔（IMA ADPCM）：用獨立通道播放，不會被其他音效切斷 */
} sfx_def_t;

typedef struct {
    uint8_t note;
    uint8_t steps;
} note_t;

typedef struct {
    const note_t *lead;
    uint16_t nlead;
    const note_t *bass;
    uint16_t nbass;
    uint16_t bpm;
    uint8_t lead_wave;
    uint8_t bass_wave;
    uint8_t loop;
    uint8_t gain;
} music_def_t;

typedef enum {
    SFX_CURSOR = 0,
    SFX_OK,
    SFX_BACK,
    SFX_DENY,
    SFX_EAT,
    SFX_HAPPY,
    SFX_SAD,
    SFX_ANGRY,
    SFX_ALERT,
    SFX_POOP,
    SFX_CLEAN,
    SFX_BATH,
    SFX_MEDICINE,
    SFX_DIZZY,
    SFX_BOING,
    SFX_PURR,
    SFX_GO,
    SFX_RIGHT,
    SFX_WRONG,
    SFX_CRACK,
    SFX_YAWN,
    SFX_TIME_RUSH,
    SFX_GAME_ENTER,
    SFX_DEATH_LOOP,
    SFX_COUNT,
} sfx_id_t;

typedef enum {
    MUSIC_BGM = 0,
    MUSIC_HATCH,
    MUSIC_EVOLVE,
    MUSIC_DEATH,
    MUSIC_WIN,
    MUSIC_LOSE,
    MUSIC_DANCE,
    MUSIC_COUNT,
} music_id_t;

extern const sfx_def_t g_sfx[SFX_COUNT];
extern const music_def_t g_music[MUSIC_COUNT];
const char *sfx_name(int id);
const char *music_name(int id);
