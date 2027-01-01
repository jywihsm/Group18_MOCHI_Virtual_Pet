#pragma once

#include <stdbool.h>
#include <stdint.h>
#include "esp_err.h"

typedef struct {
    uint32_t chunks;
    uint32_t avg_render_us;
    uint32_t max_render_us;
    uint32_t dropped_cmds;
    uint32_t write_errors;
    uint8_t music_id;
    bool music_on;
    bool sfx_on;
    bool i2s_on;
} audio_stats_t;

esp_err_t audio_task_start(bool hw_ok);
void audio_play_sfx(int sfx_id);
void audio_play_music(int music_id);
void audio_set_bgm(bool on);
void audio_stop(void);
void audio_stop_clip(void);
void audio_set_loop(int sfx_id);    /* 持續循環播放一個長音檔；-1 = 停止 */
void audio_tone(uint16_t hz, uint16_t ms);
void audio_set_volume(uint8_t level);
bool audio_mic_should_ignore(void);
void audio_get_stats(audio_stats_t *out);
