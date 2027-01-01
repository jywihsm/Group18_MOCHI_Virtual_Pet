#include "audio_task.h"

#include <math.h>
#include <string.h>
#include "app_config.h"
#include "app_shared.h"
#include "drivers/audio_i2s.h"
#include "esp_cpu.h"
#include "esp_rom_sys.h"
#include "esp_timer.h"
#include "freertos/FreeRTOS.h"
#include "freertos/task.h"
#include "pet/adpcm.h"
#include "pet/sounds.h"

typedef enum {
    ACMD_SFX = 0,
    ACMD_MUSIC,
    ACMD_BGM,
    ACMD_STOP,
    ACMD_TONE,
    ACMD_VOLUME,
    ACMD_STOP_CLIP,
    ACMD_LOOP,
} acmd_t;

typedef struct {
    uint8_t cmd;
    uint8_t id;
    uint16_t a;
    uint16_t b;
} audio_cmd_t;

typedef struct {
    uint32_t phase;
    uint32_t inc;
    int32_t dinc;
    uint8_t wave;
    int32_t noise;
} osc_t;

typedef struct {
    const note_t *notes;
    uint16_t n;
    uint16_t idx;
    uint32_t left;
    uint32_t len;
    int32_t peak;
    bool active;
    bool rest;
    osc_t osc;
} track_t;

static int16_t s_sine[256];
static uint32_t s_note_inc[128];
static uint32_t s_rate = AUDIO_SAMPLE_RATE;
static uint32_t s_lfsr = 0xACE1u;

static track_t s_lead;
static track_t s_bass;
static const music_def_t *s_music;
static int s_music_id = -1;
static uint32_t s_step_samples;
static int32_t s_music_gain;
static bool s_bgm_wanted;

static const sfx_def_t *s_sfx;
static uint8_t s_seg;
static uint32_t s_seg_pos;
static uint32_t s_seg_len;
static int32_t s_seg_peak;
static osc_t s_sfx_osc;
static uint32_t s_pcm_pos;
static const sfx_def_t *s_clip;
static uint32_t s_clip_pos;
static adpcm_state_t s_clip_dec;
static const sfx_def_t *s_loop;     /* 要一直循環的長音檔，NULL = 沒有 */
static tone_seg_t s_tone_seg;
static sfx_def_t s_tone_def;

static int32_t s_master;
static volatile int64_t s_loud_until_us;
static audio_stats_t s_stats;
static uint64_t s_render_cycles_sum;
static bool s_hw_ok;

static const int32_t VOLUME_TABLE[4] = AUDIO_VOLUME_LEVELS;

static uint32_t hz_to_inc(uint32_t hz)
{
    return (uint32_t)(((uint64_t)hz << 32) / s_rate);
}

static void tables_init(void)
{
    for (int i = 0; i < 256; i++) {
        s_sine[i] = (int16_t)(32767.0f * sinf(2.0f * (float)M_PI * i / 256.0f));
    }
    for (int n = 0; n < 128; n++) {
        float f = 440.0f * powf(2.0f, (n - 69) / 12.0f);
        s_note_inc[n] = (uint32_t)((double)f * 4294967296.0 / s_rate);
    }
}

static int32_t lfsr_next(void)
{
    s_lfsr = (s_lfsr >> 1) ^ (-(s_lfsr & 1u) & 0xD0000001u);
    return (int32_t)(s_lfsr & 0xFFFF) - 32768;
}

static int32_t osc_sample(osc_t *o)
{
    uint32_t p = o->phase;
    uint32_t np = p + o->inc;
    o->phase = np;
    o->inc = (uint32_t)((int32_t)o->inc + o->dinc);
    switch (o->wave) {
    case WAVE_SQUARE50:
        return p < 0x80000000u ? 32767 : -32767;
    case WAVE_SQUARE25:
        return p < 0x40000000u ? 32767 : -32767;
    case WAVE_TRIANGLE: {
        int32_t v = (int32_t)(p >> 16);
        return v < 32768 ? (v * 2 - 32767) : (32767 - (v - 32768) * 2);
    }
    case WAVE_SINE:
        return s_sine[p >> 24];
    case WAVE_NOISE:
        if (np < p) {
            o->noise = lfsr_next();
        }
        return o->noise;
    default:
        return 0;
    }
}

static void track_load(track_t *t)
{
    if (t->idx >= t->n) {
        t->active = false;
        return;
    }
    const note_t *nt = &t->notes[t->idx];
    t->len = nt->steps * s_step_samples;
    t->left = t->len;
    t->rest = (nt->note == 0);
    if (!t->rest) {
        t->osc.inc = s_note_inc[nt->note & 0x7F];
        t->osc.dinc = 0;
    }
}

static void track_start(track_t *t, const note_t *notes, uint16_t n, uint8_t wave, int32_t peak)
{
    memset(t, 0, sizeof(*t));
    t->notes = notes;
    t->n = n;
    t->peak = peak;
    t->osc.wave = wave;
    t->active = n > 0;
    track_load(t);
}

static int32_t track_sample(track_t *t)
{
    if (!t->active) {
        return 0;
    }
    if (t->left == 0) {
        t->idx++;
        track_load(t);
        if (!t->active) {
            return 0;
        }
    }
    uint32_t pos = t->len - t->left;
    t->left--;
    if (t->rest) {
        return 0;
    }
    uint32_t atk = s_rate / 500;
    uint32_t rel = s_rate / 160;
    int32_t e;
    if (pos < atk) {
        e = (int32_t)(pos * 256 / atk);
    } else {
        e = 256 - (int32_t)((uint64_t)pos * 110 / t->len);
    }
    if (t->left < rel) {
        e = e * (int32_t)t->left / (int32_t)rel;
    }
    int32_t w = osc_sample(&t->osc);
    return (w * t->peak / 32768) * e / 256;
}

static void music_start(int id)
{
    if (id < 0 || id >= MUSIC_COUNT) {
        return;
    }
    s_music = &g_music[id];
    s_music_id = id;
    s_step_samples = s_rate * 60 / s_music->bpm / 4;
    s_music_gain = s_music->gain;
    track_start(&s_lead, s_music->lead, s_music->nlead, s_music->lead_wave, 5200);
    track_start(&s_bass, s_music->bass, s_music->nbass, s_music->bass_wave, 7000);
    if (id != MUSIC_BGM) {
        s_loud_until_us = INT64_MAX;
    }
}

static void music_stop(void)
{
    s_music = NULL;
    s_music_id = -1;
    s_lead.active = false;
    s_bass.active = false;
}

static bool music_active(void)
{
    return s_music != NULL;
}

static void seg_load(void)
{
    const tone_seg_t *sg = &s_sfx->segs[s_seg];
    s_seg_len = (uint32_t)sg->ms * s_rate / 1000;
    if (s_seg_len == 0) {
        s_seg_len = 1;
    }
    s_seg_pos = 0;
    s_seg_peak = sg->vol * 40;
    s_sfx_osc.wave = sg->wave;
    uint32_t i0 = hz_to_inc(sg->f0);
    uint32_t i1 = hz_to_inc(sg->f1);
    s_sfx_osc.inc = i0;
    s_sfx_osc.dinc = (int32_t)(((int64_t)i1 - (int64_t)i0) / (int64_t)s_seg_len);
}

static void sfx_start(const sfx_def_t *def)
{
    s_sfx = def;
    s_seg = 0;
    s_pcm_pos = 0;
    s_sfx_osc.phase = 0;
    if (def->nsegs > 0) {
        seg_load();
    }
    s_loud_until_us = INT64_MAX;
}

static bool sfx_active(void)
{
    return s_sfx != NULL || s_clip != NULL;
}

static void clip_start(const sfx_def_t *def)
{
    if (s_music && s_music_id != MUSIC_BGM) {
        music_stop();
    }
    s_clip = def;
    s_clip_pos = 0;
    s_clip_dec = (adpcm_state_t){ 0 };
    s_loud_until_us = INT64_MAX;
}

static int32_t clip_sample(void)
{
    uint8_t code = (s_clip->adpcm[s_clip_pos >> 1] >> ((s_clip_pos & 1) * 4)) & 0x0F;
    int32_t v = (int32_t)adpcm_decode(&s_clip_dec, code) * s_clip->pcm_vol / 255;
    if (++s_clip_pos >= s_clip->pcm_len) {
        if (s_clip == s_loop) {
            s_clip_pos = 0;
            s_clip_dec = (adpcm_state_t){ 0 };
        } else {
            s_clip = NULL;
        }
    }
    return v;
}

static int32_t sfx_sample(void)
{
    if (!s_sfx) {
        return 0;
    }
    if (s_sfx->pcm) {
        if (s_pcm_pos >= s_sfx->pcm_len) {
            s_sfx = NULL;
            return 0;
        }
        return (int32_t)s_sfx->pcm[s_pcm_pos++] * s_sfx->pcm_vol / 255;
    }
    if (s_seg_pos >= s_seg_len) {
        s_seg++;
        if (s_seg >= s_sfx->nsegs) {
            s_sfx = NULL;
            return 0;
        }
        seg_load();
    }
    const tone_seg_t *sg = &s_sfx->segs[s_seg];
    uint32_t pos = s_seg_pos++;
    if (sg->f0 == 0 || sg->vol == 0) {
        return 0;
    }
    uint32_t edge = s_rate / 400;
    int32_t e = 256;
    if (pos < edge) {
        e = (int32_t)(pos * 256 / edge);
    } else if (s_seg_len - pos < edge) {
        e = (int32_t)((s_seg_len - pos) * 256 / edge);
    }
    int32_t w = osc_sample(&s_sfx_osc);
    return (w * s_seg_peak / 32768) * e / 256;
}

static void render(int16_t *out, int frames)
{
    for (int i = 0; i < frames; i++) {
        int32_t m = 0;
        if (s_clip) {
            m = clip_sample();      /* 播長音檔時，音樂先暫停 */
        } else if (s_music) {
            m = (track_sample(&s_lead) + track_sample(&s_bass)) * s_music_gain / 256;
            if (!s_lead.active && !s_bass.active) {
                if (s_music->loop) {
                    music_start(s_music_id);
                } else {
                    music_stop();
                }
            }
        }
        int32_t s = sfx_sample();
        if (s_sfx) {
            m /= 2;
        }
        int32_t v = (m + s) * s_master / 256;
        if (v > 32767) {
            v = 32767;
        } else if (v < -32768) {
            v = -32768;
        }
        out[2 * i] = (int16_t)v;
        out[2 * i + 1] = (int16_t)v;
    }
}

static void handle_cmd(const audio_cmd_t *c)
{
    switch (c->cmd) {
    case ACMD_SFX:
        if (c->id < SFX_COUNT) {
            if (g_sfx[c->id].adpcm) {
                clip_start(&g_sfx[c->id]);
            } else if (g_sfx[c->id].nsegs > 0 || g_sfx[c->id].pcm) {
                sfx_start(&g_sfx[c->id]);
            }
        }
        break;
    case ACMD_MUSIC:
        if (!s_clip) {
            music_start(c->id);
        }
        break;
    case ACMD_BGM:
        s_bgm_wanted = c->id != 0;
        if (!s_bgm_wanted && s_music_id == MUSIC_BGM) {
            music_stop();
        }
        break;
    case ACMD_STOP:
        music_stop();
        s_sfx = NULL;
        s_clip = NULL;
        s_loop = NULL;
        break;
    case ACMD_STOP_CLIP:
        if (s_clip != s_loop) {
            s_clip = NULL;
        }
        break;
    case ACMD_LOOP:
        if (s_clip && s_clip == s_loop) {
            s_clip = NULL;
        }
        s_loop = (c->id < SFX_COUNT && g_sfx[c->id].adpcm) ? &g_sfx[c->id] : NULL;
        break;
    case ACMD_TONE:
        s_tone_seg.f0 = c->a;
        s_tone_seg.f1 = c->a;
        s_tone_seg.ms = c->b;
        s_tone_seg.wave = WAVE_SQUARE50;
        s_tone_seg.vol = 120;
        s_tone_def.segs = &s_tone_seg;
        s_tone_def.nsegs = 1;
        s_tone_def.pcm = NULL;
        sfx_start(&s_tone_def);
        break;
    case ACMD_VOLUME:
        s_master = VOLUME_TABLE[c->id > 3 ? 3 : c->id];
        break;
    default:
        break;
    }
}

static bool is_loud(void)
{
    return s_sfx != NULL || s_clip != NULL || (s_music != NULL && s_music_id != MUSIC_BGM);
}

static void audio_task(void *arg)
{
    (void)arg;
    static int16_t buf[AUDIO_CHUNK_FRAMES * 2];
    int64_t last_sound_us = 0;
    uint32_t mhz = (uint32_t)(esp_rom_get_cpu_ticks_per_us());
    if (mhz == 0) {
        mhz = 240;
    }
    xEventGroupSetBits(g_app_events, EVT_READY_AUDIO);
    for (;;) {
        bool active = music_active() || sfx_active();
        bool i2s_on = audio_i2s_is_enabled();
        TickType_t wait = (active || i2s_on) ? 0 : portMAX_DELAY;
        audio_cmd_t cmd;
        while (xQueueReceive(g_audio_cmd_queue, &cmd, wait) == pdTRUE) {
            handle_cmd(&cmd);
            wait = 0;
        }
        if (!s_clip && s_loop) {
            clip_start(s_loop);
        }
        if (!music_active() && s_bgm_wanted) {
            music_start(MUSIC_BGM);
        }
        active = music_active() || sfx_active();
        int64_t now = esp_timer_get_time();
        if (!s_hw_ok) {
            if (active) {
                render(buf, AUDIO_CHUNK_FRAMES);
                vTaskDelay(pdMS_TO_TICKS(AUDIO_CHUNK_FRAMES * 1000 / AUDIO_SAMPLE_RATE + 1));
            }
            continue;
        }
        if (active) {
            if (!audio_i2s_is_enabled()) {
                if (audio_i2s_enable() != ESP_OK) {
                    s_stats.write_errors++;
                    vTaskDelay(pdMS_TO_TICKS(50));
                    continue;
                }
            }
            xEventGroupSetBits(g_app_events, EVT_AUDIO_PLAYING);
            uint32_t c0 = esp_cpu_get_cycle_count();
            render(buf, AUDIO_CHUNK_FRAMES);
            uint32_t dc = esp_cpu_get_cycle_count() - c0;
            uint32_t us = dc / mhz;
            s_render_cycles_sum += us;
            s_stats.chunks++;
            if (us > s_stats.max_render_us) {
                s_stats.max_render_us = us;
            }
            if (is_loud()) {
                s_loud_until_us = INT64_MAX;
            } else if (s_loud_until_us == INT64_MAX) {
                s_loud_until_us = now + (int64_t)SOUND_IGNORE_AFTER_AUDIO_MS * 1000;
            }
            if (audio_i2s_write_stereo(buf, AUDIO_CHUNK_FRAMES, 200) != ESP_OK) {
                s_stats.write_errors++;
            }
            last_sound_us = now;
        } else if (audio_i2s_is_enabled()) {
            if (s_loud_until_us == INT64_MAX) {
                s_loud_until_us = now + (int64_t)SOUND_IGNORE_AFTER_AUDIO_MS * 1000;
            }
            if (now - last_sound_us > (int64_t)AUDIO_IDLE_OFF_MS * 1000) {
                audio_i2s_disable();
                xEventGroupClearBits(g_app_events, EVT_AUDIO_PLAYING);
            } else {
                memset(buf, 0, sizeof(buf));
                audio_i2s_write_stereo(buf, AUDIO_CHUNK_FRAMES, 200);
            }
        }
    }
}

esp_err_t audio_task_start(bool hw_ok)
{
    s_hw_ok = hw_ok;
    s_rate = AUDIO_SAMPLE_RATE;
    tables_init();
    s_master = VOLUME_TABLE[g_settings.volume > 3 ? 3 : g_settings.volume];
    g_audio_cmd_queue = xQueueCreate(AUDIO_CMD_QUEUE_LEN, sizeof(audio_cmd_t));
    if (g_audio_cmd_queue == NULL) {
        return ESP_ERR_NO_MEM;
    }
    BaseType_t ok = xTaskCreatePinnedToCore(audio_task, "audio", TASK_AUDIO_STACK, NULL, TASK_AUDIO_PRIO, NULL, TASK_AUDIO_CORE);
    return ok == pdPASS ? ESP_OK : ESP_ERR_NO_MEM;
}

static void send_cmd(uint8_t cmd, uint8_t id, uint16_t a, uint16_t b)
{
    if (g_audio_cmd_queue == NULL) {
        return;
    }
    audio_cmd_t c = { .cmd = cmd, .id = id, .a = a, .b = b };
    if (xQueueSend(g_audio_cmd_queue, &c, 0) != pdTRUE) {
        s_stats.dropped_cmds++;
    }
}

void audio_play_sfx(int sfx_id)
{
    if (g_settings.volume == 0) {
        return;
    }
    send_cmd(ACMD_SFX, (uint8_t)sfx_id, 0, 0);
}

void audio_play_music(int music_id)
{
    if (g_settings.volume == 0) {
        return;
    }
    send_cmd(ACMD_MUSIC, (uint8_t)music_id, 0, 0);
}

void audio_set_bgm(bool on)
{
    send_cmd(ACMD_BGM, on ? 1 : 0, 0, 0);
}

void audio_stop(void)
{
    send_cmd(ACMD_STOP, 0, 0, 0);
}

void audio_stop_clip(void)
{
    send_cmd(ACMD_STOP_CLIP, 0, 0, 0);
}

void audio_set_loop(int sfx_id)
{
    send_cmd(ACMD_LOOP, sfx_id < 0 ? 0xFF : (uint8_t)sfx_id, 0, 0);
}

void audio_tone(uint16_t hz, uint16_t ms)
{
    send_cmd(ACMD_TONE, 0, hz, ms);
}

void audio_set_volume(uint8_t level)
{
    send_cmd(ACMD_VOLUME, level, 0, 0);
}

bool audio_mic_should_ignore(void)
{
    return esp_timer_get_time() < s_loud_until_us;
}

void audio_get_stats(audio_stats_t *out)
{
    *out = s_stats;
    out->avg_render_us = s_stats.chunks ? (uint32_t)(s_render_cycles_sum / s_stats.chunks) : 0;
    out->music_id = (uint8_t)(s_music_id < 0 ? 0xFF : s_music_id);
    out->music_on = s_music != NULL;
    out->sfx_on = sfx_active();
    out->i2s_on = audio_i2s_is_enabled();
}
