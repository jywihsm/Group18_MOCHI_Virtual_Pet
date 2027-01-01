#include "sounds.h"

#include <stddef.h>
#include "app_config.h"
#include "pcm_samples.h"
/* 本機音檔（不進 git）。沒有這個檔案時，改用下面的合成音效。 */
#if __has_include("adpcm_time_rush_local.h")
#include "adpcm_time_rush_local.h"
#define HAS_TIME_RUSH_PCM 1
#else
#define HAS_TIME_RUSH_PCM 0
#endif
#if __has_include("adpcm_game_enter_local.h")
#include "adpcm_game_enter_local.h"
#define HAS_GAME_ENTER_PCM 1
#else
#define HAS_GAME_ENTER_PCM 0
#endif
#if __has_include("adpcm_death_loop_local.h")
#include "adpcm_death_loop_local.h"
#define HAS_DEATH_LOOP 1
#else
#define HAS_DEATH_LOOP 0
#endif

#define N(x) (sizeof(x) / sizeof((x)[0]))

static const tone_seg_t seg_cursor[] = {
    { 1500, 1500, 18, WAVE_SQUARE25, 80 },
};
static const tone_seg_t seg_ok[] = {
    { 880, 880, 40, WAVE_SQUARE25, 100 },
    { 1320, 1320, 60, WAVE_SQUARE25, 100 },
};
static const tone_seg_t seg_back[] = {
    { 990, 660, 70, WAVE_SQUARE25, 90 },
};
static const tone_seg_t seg_deny[] = {
    { 196, 196, 90, WAVE_SQUARE50, 110 },
    { 0, 0, 40, WAVE_SQUARE50, 0 },
    { 196, 196, 120, WAVE_SQUARE50, 110 },
};
static const tone_seg_t seg_alert[] = {
    { 1760, 1760, 70, WAVE_SQUARE25, 110 },
    { 0, 0, 60, WAVE_SQUARE25, 0 },
    { 1760, 1760, 70, WAVE_SQUARE25, 110 },
    { 0, 0, 60, WAVE_SQUARE25, 0 },
    { 2093, 2093, 120, WAVE_SQUARE25, 110 },
};
static const tone_seg_t seg_poop[] = {
    { 520, 140, 260, WAVE_TRIANGLE, 200 },
    { 0, 0, 30, WAVE_TRIANGLE, 0 },
    { 180, 120, 80, WAVE_TRIANGLE, 200 },
};
static const tone_seg_t seg_clean[] = {
    { 300, 1800, 260, WAVE_SQUARE25, 80 },
    { 1800, 2400, 60, WAVE_SINE, 140 },
};
static const tone_seg_t seg_bath[] = {
    { 500, 1000, 45, WAVE_SINE, 170 },
    { 0, 0, 35, WAVE_SINE, 0 },
    { 650, 1250, 45, WAVE_SINE, 170 },
    { 0, 0, 35, WAVE_SINE, 0 },
    { 450, 900, 45, WAVE_SINE, 170 },
    { 0, 0, 35, WAVE_SINE, 0 },
    { 800, 1500, 50, WAVE_SINE, 170 },
};
static const tone_seg_t seg_medicine[] = {
    { 1000, 1500, 80, WAVE_SINE, 170 },
    { 1500, 2000, 110, WAVE_SINE, 170 },
};
static const tone_seg_t seg_dizzy[] = {
    { 900, 700, 60, WAVE_TRIANGLE, 190 },
    { 800, 600, 60, WAVE_TRIANGLE, 190 },
    { 700, 500, 60, WAVE_TRIANGLE, 190 },
    { 600, 400, 60, WAVE_TRIANGLE, 190 },
    { 500, 250, 120, WAVE_TRIANGLE, 190 },
};
static const tone_seg_t seg_purr[] = {
    { 280, 340, 120, WAVE_TRIANGLE, 170 },
    { 340, 300, 160, WAVE_TRIANGLE, 150 },
};
static const tone_seg_t seg_go[] = {
    { 2000, 2000, 90, WAVE_SQUARE50, 110 },
};
static const tone_seg_t seg_right[] = {
    { 1047, 1047, 60, WAVE_SQUARE25, 100 },
    { 1319, 1319, 60, WAVE_SQUARE25, 100 },
    { 1568, 1568, 100, WAVE_SQUARE25, 100 },
};
static const tone_seg_t seg_wrong[] = {
    { 320, 200, 220, WAVE_SQUARE50, 100 },
};
static const tone_seg_t seg_crack[] = {
    { 6000, 6000, 35, WAVE_NOISE, 170 },
    { 0, 0, 50, WAVE_NOISE, 0 },
    { 6000, 6000, 60, WAVE_NOISE, 170 },
};
static const tone_seg_t seg_yawn[] = {
    { 500, 700, 200, WAVE_TRIANGLE, 150 },
    { 700, 350, 350, WAVE_TRIANGLE, 150 },
};
#if !HAS_TIME_RUSH_PCM
/* 時間衝刺：滴答聲越走越快，接上滑音，最後一聲亮音（約 2.3 秒，原創） */
static const tone_seg_t seg_time_rush[] = {
    { 1500, 1125, 14, WAVE_SQUARE25, 120 }, { 0, 0, 230, WAVE_SQUARE25, 0 },
    { 1205, 903, 14, WAVE_SQUARE25, 120 }, { 0, 0, 200, WAVE_SQUARE25, 0 },
    { 1610, 1207, 14, WAVE_SQUARE25, 120 }, { 0, 0, 170, WAVE_SQUARE25, 0 },
    { 1315, 986, 14, WAVE_SQUARE25, 120 }, { 0, 0, 145, WAVE_SQUARE25, 0 },
    { 1720, 1290, 14, WAVE_SQUARE25, 120 }, { 0, 0, 120, WAVE_SQUARE25, 0 },
    { 1425, 1068, 14, WAVE_SQUARE25, 120 }, { 0, 0, 100, WAVE_SQUARE25, 0 },
    { 1830, 1372, 14, WAVE_SQUARE25, 120 }, { 0, 0, 82, WAVE_SQUARE25, 0 },
    { 1535, 1151, 14, WAVE_SQUARE25, 120 }, { 0, 0, 66, WAVE_SQUARE25, 0 },
    { 1940, 1455, 14, WAVE_SQUARE25, 120 }, { 0, 0, 52, WAVE_SQUARE25, 0 },
    { 1645, 1233, 14, WAVE_SQUARE25, 120 }, { 0, 0, 40, WAVE_SQUARE25, 0 },
    { 2050, 1537, 14, WAVE_SQUARE25, 120 }, { 0, 0, 30, WAVE_SQUARE25, 0 },
    { 1755, 1316, 14, WAVE_SQUARE25, 120 }, { 0, 0, 22, WAVE_SQUARE25, 0 },
    { 2160, 1620, 14, WAVE_SQUARE25, 120 }, { 0, 0, 16, WAVE_SQUARE25, 0 },
    { 1865, 1398, 14, WAVE_SQUARE25, 120 }, { 0, 0, 12, WAVE_SQUARE25, 0 },
    { 260, 2400, 420, WAVE_TRIANGLE, 190 },
    { 0, 0, 40, WAVE_TRIANGLE, 0 },
    { 1175, 1175, 70, WAVE_SQUARE25, 110 },
    { 1760, 1760, 260, WAVE_SINE, 200 },
};
#endif
#if !HAS_GAME_ENTER_PCM
static const tone_seg_t seg_game_enter[] = {
    { 587, 587, 70, WAVE_SQUARE25, 100 },
    { 880, 880, 70, WAVE_SQUARE25, 100 },
    { 740, 740, 70, WAVE_SQUARE25, 100 },
    { 1175, 1175, 160, WAVE_SQUARE25, 100 },
};
#endif

const sfx_def_t g_sfx[SFX_COUNT] = {
    [SFX_CURSOR] = { seg_cursor, N(seg_cursor), NULL, 0, 0 },
    [SFX_OK] = { seg_ok, N(seg_ok), NULL, 0, 0 },
    [SFX_BACK] = { seg_back, N(seg_back), NULL, 0, 0 },
    [SFX_DENY] = { seg_deny, N(seg_deny), NULL, 0, 0 },
    [SFX_EAT] = { NULL, 0, pcm_munch, PCM_MUNCH_LEN, 200 },
    [SFX_HAPPY] = { NULL, 0, pcm_voice_happy, PCM_VOICE_HAPPY_LEN, 200 },
    [SFX_SAD] = { NULL, 0, pcm_voice_sad, PCM_VOICE_SAD_LEN, 200 },
    [SFX_ANGRY] = { NULL, 0, pcm_voice_angry, PCM_VOICE_ANGRY_LEN, 200 },
    [SFX_ALERT] = { seg_alert, N(seg_alert), NULL, 0, 0 },
    [SFX_POOP] = { seg_poop, N(seg_poop), NULL, 0, 0 },
    [SFX_CLEAN] = { seg_clean, N(seg_clean), NULL, 0, 0 },
    [SFX_BATH] = { seg_bath, N(seg_bath), NULL, 0, 0 },
    [SFX_MEDICINE] = { seg_medicine, N(seg_medicine), NULL, 0, 0 },
    [SFX_DIZZY] = { seg_dizzy, N(seg_dizzy), NULL, 0, 0 },
    [SFX_BOING] = { NULL, 0, pcm_boing, PCM_BOING_LEN, 200 },
    [SFX_PURR] = { seg_purr, N(seg_purr), NULL, 0, 0 },
    [SFX_GO] = { seg_go, N(seg_go), NULL, 0, 0 },
    [SFX_RIGHT] = { seg_right, N(seg_right), NULL, 0, 0 },
    [SFX_WRONG] = { seg_wrong, N(seg_wrong), NULL, 0, 0 },
    [SFX_CRACK] = { seg_crack, N(seg_crack), NULL, 0, 0 },
    [SFX_YAWN] = { seg_yawn, N(seg_yawn), NULL, 0, 0 },
#if HAS_TIME_RUSH_PCM
    [SFX_TIME_RUSH] = { .adpcm = adpcm_time_rush, .pcm_len = ADPCM_TIME_RUSH_SAMPLES, .pcm_vol = TIME_RUSH_PCM_VOL },
#else
    [SFX_TIME_RUSH] = { seg_time_rush, N(seg_time_rush), NULL, 0, 0 },
#endif
#if HAS_GAME_ENTER_PCM
    [SFX_GAME_ENTER] = { .adpcm = adpcm_game_enter, .pcm_len = ADPCM_GAME_ENTER_SAMPLES, .pcm_vol = GAME_ENTER_PCM_VOL },
#else
    [SFX_GAME_ENTER] = { seg_game_enter, N(seg_game_enter), NULL, 0, 0 },
#endif
#if HAS_DEATH_LOOP
    [SFX_DEATH_LOOP] = { .adpcm = adpcm_death_loop, .pcm_len = ADPCM_DEATH_LOOP_SAMPLES, .pcm_vol = DEATH_LOOP_PCM_VOL },
#endif
};

static const note_t bgm_lead[] = {
    { 76, 2 }, { 79, 2 }, { 84, 4 }, { 83, 2 }, { 79, 2 }, { 81, 4 },
    { 79, 2 }, { 76, 2 }, { 77, 2 }, { 74, 2 }, { 76, 8 },
    { 74, 2 }, { 76, 2 }, { 77, 4 }, { 81, 2 }, { 79, 2 }, { 77, 4 },
    { 76, 2 }, { 74, 2 }, { 72, 2 }, { 74, 2 }, { 67, 8 },
    { 76, 2 }, { 79, 2 }, { 84, 4 }, { 83, 2 }, { 79, 2 }, { 81, 4 },
    { 79, 2 }, { 76, 2 }, { 77, 2 }, { 81, 2 }, { 79, 8 },
    { 77, 2 }, { 76, 2 }, { 74, 2 }, { 77, 2 }, { 76, 2 }, { 74, 2 }, { 72, 2 }, { 71, 2 },
    { 72, 8 }, { 0, 8 },
};
static const note_t bgm_bass[] = {
    { 48, 4 }, { 55, 4 }, { 48, 4 }, { 55, 4 },
    { 48, 4 }, { 55, 4 }, { 52, 4 }, { 55, 4 },
    { 53, 4 }, { 60, 4 }, { 53, 4 }, { 60, 4 },
    { 43, 4 }, { 50, 4 }, { 43, 4 }, { 47, 4 },
    { 48, 4 }, { 55, 4 }, { 48, 4 }, { 55, 4 },
    { 53, 4 }, { 57, 4 }, { 48, 4 }, { 55, 4 },
    { 53, 4 }, { 53, 4 }, { 43, 4 }, { 43, 4 },
    { 48, 8 }, { 0, 8 },
};
static const note_t hatch_lead[] = {
    { 72, 1 }, { 76, 1 }, { 79, 1 }, { 84, 3 }, { 0, 2 }, { 79, 1 }, { 84, 5 },
};
static const note_t hatch_bass[] = {
    { 48, 4 }, { 55, 4 }, { 60, 6 },
};
static const note_t evolve_lead[] = {
    { 67, 2 }, { 72, 2 }, { 76, 2 }, { 79, 2 }, { 84, 4 }, { 83, 2 }, { 84, 2 },
    { 88, 2 }, { 86, 2 }, { 84, 8 },
};
static const note_t evolve_bass[] = {
    { 48, 8 }, { 53, 8 }, { 55, 8 }, { 48, 8 },
};
static const note_t death_lead[] = {
    { 69, 4 }, { 67, 4 }, { 65, 4 }, { 64, 8 }, { 62, 4 }, { 61, 4 }, { 62, 12 },
};
static const note_t death_bass[] = {
    { 50, 16 }, { 45, 8 }, { 38, 16 },
};
static const note_t win_lead[] = {
    { 76, 1 }, { 79, 1 }, { 84, 1 }, { 88, 4 },
};
static const note_t win_bass[] = {
    { 48, 3 }, { 60, 4 },
};
static const note_t lose_lead[] = {
    { 67, 2 }, { 66, 2 }, { 65, 2 }, { 64, 6 },
};
static const note_t lose_bass[] = {
    { 43, 6 }, { 36, 6 },
};
static const note_t dance_lead[] = {
    { 72, 1 }, { 0, 1 }, { 76, 1 }, { 0, 1 }, { 79, 1 }, { 76, 1 }, { 84, 2 }, { 81, 1 }, { 0, 1 }, { 79, 1 }, { 76, 1 }, { 74, 2 }, { 79, 2 },
    { 77, 1 }, { 0, 1 }, { 81, 1 }, { 0, 1 }, { 84, 1 }, { 81, 1 }, { 79, 2 }, { 76, 1 }, { 0, 1 }, { 74, 1 }, { 76, 1 }, { 72, 4 },
    { 72, 1 }, { 0, 1 }, { 76, 1 }, { 0, 1 }, { 79, 1 }, { 76, 1 }, { 84, 2 }, { 81, 1 }, { 0, 1 }, { 79, 1 }, { 76, 1 }, { 74, 2 }, { 79, 2 },
    { 77, 1 }, { 0, 1 }, { 81, 1 }, { 0, 1 }, { 84, 1 }, { 81, 1 }, { 79, 2 }, { 76, 1 }, { 0, 1 }, { 74, 1 }, { 76, 1 }, { 72, 4 },
};
static const note_t dance_bass[] = {
    { 48, 2 }, { 55, 2 }, { 48, 2 }, { 55, 2 }, { 48, 2 }, { 55, 2 }, { 48, 2 }, { 55, 2 },
    { 53, 2 }, { 60, 2 }, { 53, 2 }, { 60, 2 }, { 55, 2 }, { 50, 2 }, { 48, 4 },
    { 48, 2 }, { 55, 2 }, { 48, 2 }, { 55, 2 }, { 48, 2 }, { 55, 2 }, { 48, 2 }, { 55, 2 },
    { 53, 2 }, { 60, 2 }, { 53, 2 }, { 60, 2 }, { 55, 2 }, { 50, 2 }, { 48, 4 },
};

const music_def_t g_music[MUSIC_COUNT] = {
    [MUSIC_BGM] = { bgm_lead, N(bgm_lead), bgm_bass, N(bgm_bass), 112, WAVE_SQUARE25, WAVE_TRIANGLE, 1, 120 },
    [MUSIC_HATCH] = { hatch_lead, N(hatch_lead), hatch_bass, N(hatch_bass), 150, WAVE_SQUARE25, WAVE_TRIANGLE, 0, 220 },
    [MUSIC_EVOLVE] = { evolve_lead, N(evolve_lead), evolve_bass, N(evolve_bass), 150, WAVE_SQUARE50, WAVE_TRIANGLE, 0, 220 },
    [MUSIC_DEATH] = { death_lead, N(death_lead), death_bass, N(death_bass), 80, WAVE_TRIANGLE, WAVE_TRIANGLE, 0, 240 },
    [MUSIC_WIN] = { win_lead, N(win_lead), win_bass, N(win_bass), 160, WAVE_SQUARE25, WAVE_TRIANGLE, 0, 220 },
    [MUSIC_LOSE] = { lose_lead, N(lose_lead), lose_bass, N(lose_bass), 120, WAVE_SQUARE50, WAVE_TRIANGLE, 0, 220 },
    [MUSIC_DANCE] = { dance_lead, N(dance_lead), dance_bass, N(dance_bass), 140, WAVE_SQUARE25, WAVE_TRIANGLE, 0, 200 },
};

const char *sfx_name(int id)
{
    static const char *names[SFX_COUNT] = {
        "CURSOR", "OK", "BACK", "DENY", "EAT", "HAPPY", "SAD", "ANGRY", "ALERT", "POOP", "CLEAN",
        "BATH", "MEDICINE", "DIZZY", "BOING", "PURR", "GO", "RIGHT", "WRONG", "CRACK", "YAWN", "TIME_RUSH", "GAME_ENTER", "DEATH_LOOP",
    };
    return (id >= 0 && id < SFX_COUNT) ? names[id] : "?";
}

const char *music_name(int id)
{
    static const char *names[MUSIC_COUNT] = { "BGM", "HATCH", "EVOLVE", "DEATH", "WIN", "LOSE", "DANCE" };
    return (id >= 0 && id < MUSIC_COUNT) ? names[id] : "?";
}
