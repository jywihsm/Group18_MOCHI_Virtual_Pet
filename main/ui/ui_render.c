#include "ui_render.h"

#include <stdio.h>
#include <string.h>
#include "app_config.h"
#include "drivers/oled_gfx.h"
#include "pet/sprites.h"

#define SAFE_L    UI_MARGIN_X
#define SAFE_R    (GFX_W - UI_MARGIN_X)
#define SAFE_W    (GFX_W - 2 * UI_MARGIN_X)
#define SAFE_T    UI_MARGIN_Y
#define SAFE_B    (GFX_H - UI_MARGIN_Y)
#define TITLE_LINE_Y (SAFE_T + 8)
#define BOTTOM_Y  (SAFE_B - 8)

#define FLOOR_Y   52
#define PET_Y     20
#define BUBBLE_DX 28
#define BUBBLE_Y  12

typedef struct {
    const sprite_t *body[2];
    int8_t ex[2];
    int8_t ey[2];
    int8_t mx[2];
    int8_t my[2];
} body_def_t;

typedef struct {
    const sprite_t *eyes;
    const sprite_t *mouth;
    int dx;
    int dy;
    int frame;
    uint8_t stage;
    uint8_t form;
    uint8_t hidden;
    uint8_t flip_v;
} pose_t;

static const body_def_t BODY_BABY = { { &SPR_BABY0, &SPR_BABY1 }, { 9, 9 }, { 18, 20 }, { 12, 12 }, { 24, 26 } };
static const body_def_t BODY_SUNNY = { { &SPR_SUNNY0, &SPR_SUNNY1 }, { 9, 9 }, { 16, 18 }, { 12, 12 }, { 23, 25 } };
static const body_def_t BODY_GRUMPY = { { &SPR_GRUMPY0, &SPR_GRUMPY1 }, { 9, 9 }, { 17, 19 }, { 12, 12 }, { 24, 26 } };

static const char *MENU_LABELS[MENU_COUNT] = { "FEED", "CLEAN", "BATH", "DOCTOR", "GAME", "STATUS", "LIGHTS", "SETUP" };
static const sprite_t *MENU_ICONS[MENU_COUNT] = {
    &SPR_MENU_FEED, &SPR_MENU_CLEAN, &SPR_MENU_BATH, &SPR_MENU_DOCTOR,
    &SPR_MENU_GAME, &SPR_MENU_STATUS, &SPR_MENU_LIGHT, &SPR_MENU_SETUP,
};

const char *ui_menu_label(uint8_t item)
{
    return item < MENU_COUNT ? MENU_LABELS[item] : "?";
}

static void spr(const sprite_t *s, int x, int y)
{
    gfx_bitmap(x, y, s->data, s->w, s->h, GFX_SET, 0);
}

static void spr_flags(const sprite_t *s, int x, int y, uint8_t flags)
{
    gfx_bitmap(x, y, s->data, s->w, s->h, GFX_SET, flags);
}

static uint32_t elapsed(const ui_model_t *m)
{
    return m->now_ms - m->anim_start_ms;
}

static const body_def_t *body_for(uint8_t stage, uint8_t form)
{
    if (stage == PET_STAGE_BABY) {
        return &BODY_BABY;
    }
    return form == PET_FORM_GRUMPY ? &BODY_GRUMPY : &BODY_SUNNY;
}

static void draw_creature(int x, int y, const pose_t *p, uint32_t now)
{
    if (p->hidden) {
        return;
    }
    if (p->stage == PET_STAGE_EGG) {
        spr(&SPR_EGG0, x, y);
        return;
    }
    const body_def_t *b = body_for(p->stage, p->form);
    int f = p->frame & 1;
    uint8_t fl = p->flip_v ? GFX_FLIP_V : 0;
    const sprite_t *body = b->body[f];
    gfx_fill_rect(x + 3, y + 12, 26, 18, GFX_CLEAR);
    spr_flags(body, x, y, fl);
    int ex = x + b->ex[f];
    int ey = p->flip_v ? y + 31 - b->ey[f] - p->eyes->h + 1 : y + b->ey[f];
    int mx = x + b->mx[f];
    int my = p->flip_v ? y + 31 - b->my[f] - p->mouth->h + 1 : y + b->my[f];
    spr_flags(p->eyes, ex, ey, fl);
    spr_flags(p->mouth, mx, my, fl);
    if (p->stage == PET_STAGE_ELDER && !p->flip_v) {
        spr(&SPR_BROWS_ELDER, ex, ey - 3);
        spr(&SPR_CANE, x + 29, y + 15);
    }
    (void)now;
}

static void draw_floor(void)
{
    for (int x = SAFE_L; x < SAFE_R; x += 3) {
        gfx_pixel(x, FLOOR_Y, GFX_SET);
    }
}

static void draw_bottom_text(const char *s, bool inverse)
{
    if (inverse) {
        int w = gfx_text_width(s, 1) + 6;
        if (w > SAFE_W) {
            w = SAFE_W;
        }
        gfx_fill_rect((GFX_W - w) / 2, BOTTOM_Y - 1, w, 9, GFX_SET);
        gfx_text_center(BOTTOM_Y, s, 1, GFX_CLEAR);
    } else {
        gfx_text_center(BOTTOM_Y, s, 1, GFX_SET);
    }
}

static void draw_status_bar(const ui_model_t *m)
{
    const pet_t *p = &m->pet;
    int x = SAFE_L;
    bool blink = (m->now_ms / 500) % 2;
    uint8_t urgent = PET_CALL_HUNGRY | PET_CALL_POOP | PET_CALL_SICK | PET_CALL_DIRTY | PET_CALL_SAD | PET_CALL_SLEEPY;
    if (pet_is_hatched(p) && (p->calls & urgent)) {
        if (blink) {
            spr(&SPR_ICON_ALERT, x, SAFE_T);
        }
        x += 7;
    }
    if (p->sick) {
        spr(&SPR_ICON_SICK, x, SAFE_T);
        x += 9;
    }
    if (p->asleep) {
        spr(&SPR_ICON_SLEEP, x, SAFE_T);
        x += 9;
    }
    if (p->env.climate == CLIMATE_COLD) {
        spr(&SPR_ICON_COLD, x, SAFE_T);
        x += 9;
    } else if (p->env.climate == CLIMATE_HOT) {
        spr(&SPR_ICON_HOT, x, SAFE_T);
        x += 9;
    }
    if (m->volume == 0) {
        spr(&SPR_ICON_MUTE, x, SAFE_T);
        x += 9;
    }
    char buf[12];
    if (m->time_scale > 1) {
        snprintf(buf, sizeof(buf), "x%u", (unsigned)m->time_scale);
        int w = gfx_text_width(buf, 1);
        gfx_text_right(SAFE_R, SAFE_T, buf, 1, GFX_SET);
        spr(&SPR_ICON_FAST, SAFE_R - w - 10, SAFE_T);
    } else if (p->stage != PET_STAGE_DEAD) {
        uint32_t d = p->age_s / 86400;
        uint32_t h = (p->age_s / 3600) % 24;
        if (p->stage == PET_STAGE_EGG) {
            snprintf(buf, sizeof(buf), "EGG");
        } else {
            snprintf(buf, sizeof(buf), "%lud%02luh", (unsigned long)d, (unsigned long)h);
        }
        gfx_text_right(SAFE_R, SAFE_T, buf, 1, GFX_SET);
    }
    if (m->combo_pct > 0) {
        gfx_fill_rect(SAFE_L, SAFE_T + 9, m->combo_pct * SAFE_W / 100, 2, GFX_SET);
    }
}

static void draw_night(const ui_model_t *m)
{
    spr(&SPR_MENU_LIGHT, SAFE_L, 12);
    static const uint8_t stars[][2] = { { 28, 14 }, { 44, 24 }, { 70, 12 }, { 90, 22 }, { 112, 14 } };
    for (unsigned i = 0; i < sizeof(stars) / sizeof(stars[0]); i++) {
        if (((m->now_ms / 700) + i) % 3) {
            gfx_pixel(stars[i][0], stars[i][1], GFX_SET);
        }
    }
}

static void draw_poops(const ui_model_t *m)
{
    const sprite_t *s = ((m->now_ms / 500) % 2) ? &SPR_POOP1 : &SPR_POOP0;
    for (int i = 0; i < m->pet.poop && i < PET_POOP_MAX; i++) {
        int px = SAFE_R - 28 + (i % 2) * 14;
        int py = FLOOR_Y - 11 - (i / 2) * 12;
        spr(s, px, py);
    }
}

static void base_pose(const ui_model_t *m, pose_t *ps)
{
    const pet_t *p = &m->pet;
    memset(ps, 0, sizeof(*ps));
    ps->stage = p->stage;
    ps->form = p->form;
    ps->frame = (m->now_ms / 450) % 2;
    ps->eyes = &SPR_EYES_OPEN;
    ps->mouth = &SPR_MOUTH_SMILE;
    if (p->asleep) {
        ps->eyes = &SPR_EYES_SLEEP;
        ps->mouth = &SPR_MOUTH_FLAT;
        ps->frame = (m->now_ms / 1400) % 2;
    } else if (p->env.upside_down) {
        ps->eyes = &SPR_EYES_ANGRY;
        ps->mouth = &SPR_MOUTH_OPEN;
    } else if (p->sick) {
        ps->eyes = &SPR_EYES_TIRED;
        ps->mouth = &SPR_MOUTH_WAVY;
        ps->frame = (m->now_ms / 900) % 2;
    } else if (p->env.climate == CLIMATE_COLD) {
        ps->eyes = &SPR_EYES_SAD;
        ps->mouth = &SPR_MOUTH_WAVY;
        ps->dx = (m->frame % 2) ? 1 : -1;
    } else if (p->env.climate == CLIMATE_HOT) {
        ps->eyes = &SPR_EYES_TIRED;
        ps->mouth = &SPR_MOUTH_TONGUE;
    } else if (p->calls & PET_CALL_HUNGRY) {
        ps->eyes = &SPR_EYES_SAD;
        ps->mouth = &SPR_MOUTH_OPEN;
    } else if (p->calls & PET_CALL_SLEEPY) {
        ps->eyes = &SPR_EYES_TIRED;
        ps->mouth = &SPR_MOUTH_FLAT;
        ps->frame = (m->now_ms / 1000) % 2;
    } else if (p->stat[STAT_MOOD] < 30.0f) {
        ps->eyes = &SPR_EYES_SAD;
        ps->mouth = &SPR_MOUTH_FROWN;
    } else if ((m->now_ms % 3200) < 160) {
        ps->eyes = &SPR_EYES_BLINK;
    }
}

static void base_extras(const ui_model_t *m, int x)
{
    const pet_t *p = &m->pet;
    if (p->asleep) {
        int rise = (m->now_ms / 250) % 8;
        spr(&SPR_ZZZ, x + BUBBLE_DX, BUBBLE_Y + 6 - rise);
    } else if (p->env.upside_down) {
        if ((m->now_ms / 300) % 2) {
            spr(&SPR_ANGER, x + BUBBLE_DX, BUBBLE_Y + 2);
        }
    } else if (p->sick || p->env.climate == CLIMATE_HOT) {
        spr(&SPR_SWEAT, x + 27, PET_Y + 8 + (int)((m->now_ms / 300) % 3));
    } else if (p->env.climate == CLIMATE_COLD) {
        spr(&SPR_SHIVER, x - 3, PET_Y + 16);
        spr(&SPR_SHIVER, x + 33, PET_Y + 16);
    }
    if (pet_is_hatched(p) && p->stat[STAT_CLEAN] < 30.0f) {
        spr(((m->now_ms / 400) % 2) ? &SPR_STINK1 : &SPR_STINK0, x + 11, BUBBLE_Y - 1);
    }
}

static int jump_offset(uint32_t t, uint32_t period, int height)
{
    uint32_t ph = t % period;
    uint32_t half = period / 2;
    int v = (int)(ph < half ? ph : period - ph);
    return -(v * height) / (int)half;
}

static void draw_sparkles(uint32_t t, int cx, int cy, int r)
{
    static const int8_t ring[8][2] = { { 0, -1 }, { 1, -1 }, { 1, 0 }, { 1, 1 }, { 0, 1 }, { -1, 1 }, { -1, 0 }, { -1, -1 } };
    for (int i = 0; i < 8; i += 2) {
        int k = (i + (int)(t / 150)) % 8;
        const sprite_t *s = ((t / 200 + i) % 2) ? &SPR_SPARKLE0 : &SPR_SPARKLE1;
        spr(s, cx + ring[k][0] * r - 3, cy + ring[k][1] * r - 3);
    }
}

static void draw_home(const ui_model_t *m)
{
    const pet_t *p = &m->pet;
    bool night = p->asleep || m->sensors.dark;
    if (night && p->stage != PET_STAGE_DEAD) {
        draw_night(m);
    }
    draw_status_bar(m);
    draw_floor();

    uint32_t t = elapsed(m);
    bool anim = m->anim != ANIM_NONE && t < m->anim_dur_ms;

    if (p->stage == PET_STAGE_DEAD && !(anim && m->anim == ANIM_DIE)) {
        spr(&SPR_TOMB, 40, FLOOR_Y - 28);
        int bob = ((m->now_ms / 600) % 2) ? 0 : 2;
        spr(((m->now_ms / 400) % 2) ? &SPR_GHOST1 : &SPR_GHOST0, 72, 10 + bob);
        draw_bottom_text("R.I.P.  OK:new egg", false);
        return;
    }

    if (p->stage == PET_STAGE_EGG && !(anim && m->anim == ANIM_HATCH)) {
        int dx = 0;
        if (anim && m->anim == ANIM_WOBBLE) {
            dx = ((t / 80) % 2) ? 2 : -2;
        } else if ((m->now_ms % 2400) < 300) {
            dx = ((m->now_ms / 75) % 2) ? 1 : -1;
        }
        const sprite_t *egg = (p->stage_s * 10 >= PET_EGG_HATCH_S * 7) ? &SPR_EGG1 : &SPR_EGG0;
        spr(egg, 48 + dx, PET_Y);
        int pct = (int)(p->stage_s * 100 / PET_EGG_HATCH_S);
        if (pct > 100) {
            pct = 100;
        }
        gfx_rect(30, BOTTOM_Y, 68, 7, GFX_SET);
        gfx_fill_rect(32, BOTTOM_Y + 2, pct * 64 / 100, 3, GFX_SET);
        return;
    }

    pose_t ps;
    base_pose(m, &ps);
    int x = m->pet_x;
    int y = PET_Y;
    bool draw_base_extras = true;

    if (anim) {
        draw_base_extras = false;
        switch (m->anim) {
        case ANIM_EAT_MEAL:
        case ANIM_EAT_SNACK: {
            x = 40;
            ps.eyes = &SPR_EYES_HAPPY;
            ps.mouth = ((t / 220) % 2) ? &SPR_MOUTH_OPEN : &SPR_MOUTH_CHEW;
            int stage = (int)(t * 3 / m->anim_dur_ms);
            const sprite_t *food;
            if (m->anim == ANIM_EAT_MEAL) {
                food = stage == 0 ? &SPR_BOWL0 : (stage == 1 ? &SPR_BOWL1 : &SPR_BOWL2);
            } else {
                food = stage == 0 ? &SPR_CAKE0 : (stage == 1 ? &SPR_CAKE1 : &SPR_CAKE2);
            }
            spr(food, 76, FLOOR_Y - food->h);
            break;
        }
        case ANIM_REFUSE:
            ps.eyes = &SPR_EYES_BLINK;
            ps.mouth = &SPR_MOUTH_FLAT;
            ps.dx = ((t / 120) % 2) ? 2 : -2;
            break;
        case ANIM_CLEAN: {
            ps.eyes = &SPR_EYES_HAPPY;
            int bx = SAFE_R - 16 - (int)(t * 40 / m->anim_dur_ms);
            spr(&SPR_MENU_CLEAN, bx, FLOOR_Y - 15);
            draw_sparkles(t, 108, 40, 9);
            break;
        }
        case ANIM_BATH:
            ps.eyes = &SPR_EYES_HAPPY;
            ps.mouth = &SPR_MOUTH_SMILE;
            spr(((t / 250) % 2) ? &SPR_BUBBLES1 : &SPR_BUBBLES0, x - 6, y + 4);
            spr(((t / 250) % 2) ? &SPR_BUBBLES0 : &SPR_BUBBLES1, x + 22, y + 12);
            break;
        case ANIM_MEDICINE: {
            int px = 90 - (int)(t * 50 / m->anim_dur_ms);
            if (t < m->anim_dur_ms * 2 / 3) {
                ps.mouth = &SPR_MOUTH_OPEN;
                spr(&SPR_PILL, px, y + 20);
            } else {
                ps.eyes = &SPR_EYES_HAPPY;
                ps.mouth = &SPR_MOUTH_CHEW;
            }
            break;
        }
        case ANIM_HAPPY:
        case ANIM_PLAY:
            ps.eyes = &SPR_EYES_HAPPY;
            ps.mouth = &SPR_MOUTH_OPEN;
            ps.dy = jump_offset(t, 500, 6);
            ps.frame = ps.dy < -3 ? 0 : 1;
            spr(&SPR_NOTE, x + BUBBLE_DX, BUBBLE_Y + 2 - (int)((t / 200) % 4));
            break;
        case ANIM_LOVE:
        case ANIM_CUDDLE:
            ps.eyes = &SPR_EYES_HAPPY;
            ps.mouth = &SPR_MOUTH_SMILE;
            spr(&SPR_HEART, x + BUBBLE_DX, BUBBLE_Y + 4 - (int)((t / 150) % 6));
            if (m->anim == ANIM_LOVE) {
                ps.dy = jump_offset(t, 600, 3);
            }
            break;
        case ANIM_ANNOYED:
        case ANIM_ANGRY:
        case ANIM_PROTEST:
            ps.eyes = &SPR_EYES_ANGRY;
            ps.mouth = (m->anim == ANIM_PROTEST) ? &SPR_MOUTH_OPEN : &SPR_MOUTH_FROWN;
            ps.dx = ((t / 90) % 2) ? 1 : -1;
            if ((t / 250) % 2) {
                spr(&SPR_ANGER, x + BUBBLE_DX, BUBBLE_Y + 2);
            }
            break;
        case ANIM_DIZZY: {
            ps.eyes = ((t / 200) % 2) ? &SPR_EYES_SPIRAL1 : &SPR_EYES_SPIRAL0;
            ps.mouth = &SPR_MOUTH_WAVY;
            ps.dx = ((t / 300) % 2) ? 1 : -1;
            static const int8_t orbit[6][2] = { { 0, -4 }, { 10, -2 }, { 13, 3 }, { 0, 6 }, { -13, 3 }, { -10, -2 } };
            for (int i = 0; i < 3; i++) {
                int k = (int)((t / 120 + i * 2) % 6);
                spr(i % 2 ? &SPR_STAR1 : &SPR_STAR0, x + 14 + orbit[k][0], y + 4 + orbit[k][1]);
            }
            break;
        }
        case ANIM_SURPRISED:
            ps.mouth = &SPR_MOUTH_O;
            ps.dy = t < 300 ? -3 : 0;
            gfx_text(x + BUBBLE_DX + 1, BUBBLE_Y, "!", 1, GFX_SET);
            break;
        case ANIM_HATCH:
            if (t < 2000) {
                ps.hidden = 1;
                int dx = ((t / 70) % 2) ? 2 : -2;
                spr(t < 1000 ? &SPR_EGG1 : &SPR_EGG2, 48 + dx, PET_Y);
            } else {
                x = 48;
                ps.eyes = &SPR_EYES_HAPPY;
                ps.mouth = &SPR_MOUTH_OPEN;
                draw_sparkles(t, x + 16, y + 18, 20);
            }
            break;
        case ANIM_EVOLVE: {
            x = 48;
            uint32_t period = t < 1200 ? 300 : (t < 2400 ? 150 : 70);
            bool old = ((t / period) % 2) == 0 && t < 3000;
            if (old) {
                ps.stage = m->anim_from_stage;
                ps.form = m->anim_from_form;
            }
            ps.eyes = &SPR_EYES_HAPPY;
            ps.mouth = &SPR_MOUTH_OPEN;
            draw_sparkles(t, x + 16, y + 16, 22);
            break;
        }
        case ANIM_DIE:
            ps.stage = m->anim_from_stage;
            ps.form = m->anim_from_form;
            ps.eyes = &SPR_EYES_X;
            ps.mouth = &SPR_MOUTH_FLAT;
            if (t > 1500) {
                ps.hidden = ((t / 120) % 2) || t > 2400;
                spr(&SPR_GHOST0, x + 4, y - (int)((t - 1500) / 60));
            }
            break;
        case ANIM_DANCE:
            ps.eyes = &SPR_EYES_HAPPY;
            ps.mouth = &SPR_MOUTH_OPEN;
            ps.dx = (int)((t / 250) % 4) * 4 - 6;
            ps.dy = jump_offset(t, 500, 4);
            ps.frame = (t / 250) % 2;
            spr(&SPR_NOTE, 8 + (int)((t / 300) % 3) * 2, 16);
            spr(&SPR_NOTE, 100, 20 - (int)((t / 250) % 4));
            break;
        case ANIM_DREAM:
            ps.eyes = &SPR_EYES_SLEEP;
            ps.mouth = &SPR_MOUTH_SMILE;
            spr(&SPR_DREAM, x + 24, SAFE_T + 8);
            spr(&SPR_CAKE0, x + 27, SAFE_T + 9);
            break;
        case ANIM_WOBBLE:
            break;
        case ANIM_YAWN:
            ps.eyes = &SPR_EYES_TIRED;
            ps.mouth = t < m->anim_dur_ms / 2 ? &SPR_MOUTH_O : &SPR_MOUTH_FLAT;
            break;
        case ANIM_WAKE:
            ps.eyes = t < 400 ? &SPR_EYES_BLINK : &SPR_EYES_OPEN;
            ps.mouth = &SPR_MOUTH_O;
            ps.dy = (t > 400 && t < 700) ? -3 : 0;
            break;
        case ANIM_SAD:
            ps.eyes = &SPR_EYES_SAD;
            ps.mouth = &SPR_MOUTH_FROWN;
            spr(&SPR_SWEAT, x + 27, y + 8);
            break;
        default:
            draw_base_extras = true;
            break;
        }
    }

    draw_creature(x + ps.dx, y + ps.dy, &ps, m->now_ms);
    if (draw_base_extras) {
        base_extras(m, x);
    }
    if (m->anim != ANIM_CLEAN || !anim) {
        draw_poops(m);
    }
    if (anim && (m->anim == ANIM_HATCH || m->anim == ANIM_EVOLVE)) {
        uint32_t flash_at = m->anim == ANIM_HATCH ? 2000 : 3000;
        if (t >= flash_at && t < flash_at + 200) {
            gfx_fill_rect(0, 0, GFX_W, GFX_H, GFX_XOR);
        }
    }

    if (m->toast[0] && (int32_t)(m->toast_until_ms - m->now_ms) > 0) {
        draw_bottom_text(m->toast, true);
    } else if (pet_is_hatched(p) && !anim) {
        const char *hint = NULL;
        if (p->calls & PET_CALL_SICK) {
            hint = "I feel sick...";
        } else if (p->calls & PET_CALL_HUNGRY) {
            hint = "I'm hungry!";
        } else if (p->calls & PET_CALL_POOP) {
            hint = "Clean up please";
        } else if (p->calls & PET_CALL_DIRTY) {
            hint = "I need a bath";
        } else if (p->calls & PET_CALL_SLEEPY) {
            hint = "So sleepy...";
        } else if (p->calls & PET_CALL_SAD) {
            hint = "Play with me?";
        }
        if (hint && ((m->now_ms / 4000) % 2) == 0) {
            draw_bottom_text(hint, false);
        }
    }
}

static void draw_title(const char *title, const char *right)
{
    gfx_text(SAFE_L, SAFE_T, title, 1, GFX_SET);
    if (right) {
        gfx_text_right(SAFE_R, SAFE_T, right, 1, GFX_SET);
    }
    gfx_hline(SAFE_L, TITLE_LINE_Y, SAFE_W, GFX_SET);
}

static void draw_menu(const ui_model_t *m)
{
    char buf[8];
    snprintf(buf, sizeof(buf), "%u/%u", (unsigned)(m->menu_index + 1), (unsigned)MENU_COUNT);
    draw_title("MENU", buf);
    const sprite_t *icon = MENU_ICONS[m->menu_index];
    gfx_bitmap_scaled(48, 12, icon->data, icon->w, icon->h, 2, GFX_SET);
    int nudge = ((m->now_ms / 400) % 2) ? 1 : 0;
    spr(&SPR_ARROW_LEFT, 22 - nudge, 23);
    spr(&SPR_ARROW_RIGHT, 101 + nudge, 23);
    gfx_text_center(46, MENU_LABELS[m->menu_index], 1, GFX_SET);
    int total = MENU_COUNT * 6;
    int x0 = (GFX_W - total) / 2;
    for (int i = 0; i < MENU_COUNT; i++) {
        if (i == m->menu_index) {
            gfx_fill_rect(x0 + i * 6, 58, 4, 4, GFX_SET);
        } else {
            gfx_rect(x0 + i * 6, 58, 4, 4, GFX_SET);
        }
    }
}

static void draw_choice_list(const char *title, const char *const *items, const sprite_t *const *icons, int n, int sel, const char *hint)
{
    char pos[8];
    snprintf(pos, sizeof(pos), "%u/%u", (unsigned)(uint8_t)(sel + 1), (unsigned)(uint8_t)n);
    draw_title(title, n > 2 ? pos : NULL);
    int first = sel > 1 ? sel - 1 : 0; /* 一頁兩項，超過就捲動 */
    for (int i = first; i < n && i < first + 2; i++) {
        int y = 14 + (i - first) * 18;
        if (i == sel) {
            gfx_fill_rect(SAFE_L, y - 2, SAFE_W, 17, GFX_SET);
        }
        gfx_mode_t mode = (i == sel) ? GFX_CLEAR : GFX_SET;
        if (icons && icons[i]) {
            gfx_bitmap(SAFE_L + 3, y + (12 - icons[i]->h) / 2, icons[i]->data, icons[i]->w, icons[i]->h, mode, 0);
        }
        gfx_text(26, y + 2, items[i], 1, mode);
    }
    if (hint) {
        gfx_text_center(BOTTOM_Y, hint, 1, GFX_SET);
    }
}

static void draw_feed(const ui_model_t *m)
{
    static const char *const items[] = { "Meal  +FULL", "Snack +MOOD" };
    const sprite_t *const icons[] = { &SPR_BOWL0, &SPR_CAKE0 };
    draw_choice_list("FEED", items, icons, 2, m->sub_index, "OK:give  BACK:exit");
}

static void draw_game_select(const ui_model_t *m)
{
    static const char *const items[] = { "Left or Right?", "Reaction time", "MOCHI Run" };
    const sprite_t *const icons[] = { &SPR_ARROW_RIGHT, &SPR_ICON_ALERT, &SPR_RUN_STONE };
    draw_choice_list("GAME", items, icons, GAME_COUNT, m->sub_index, "ENERGY -8 per game");
}

static void mini_pet(const ui_model_t *m, int x, int y, const sprite_t *eyes, const sprite_t *mouth)
{
    pose_t ps;
    memset(&ps, 0, sizeof(ps));
    ps.stage = m->pet.stage;
    ps.form = m->pet.form;
    ps.frame = (m->now_ms / 450) % 2;
    ps.eyes = eyes;
    ps.mouth = mouth;
    draw_creature(x, y, &ps, m->now_ms);
}

static void draw_game_guess(const ui_model_t *m)
{
    const game_state_t *g = &m->game;
    char buf[22];
    snprintf(buf, sizeof(buf), "%u/%u", (unsigned)(g->round + (g->phase == GAME_PHASE_END ? 0 : 1)), (unsigned)GAME_GUESS_ROUNDS);
    draw_title("LEFT/RIGHT", buf);
    snprintf(buf, sizeof(buf), "WIN %u", (unsigned)g->wins);
    gfx_text(SAFE_L, 12, buf, 1, GFX_SET);
    const sprite_t *eyes = &SPR_EYES_OPEN;
    const sprite_t *mouth = &SPR_MOUTH_SMILE;
    const char *msg = "Press < or >";
    if (g->phase == GAME_PHASE_SHOW) {
        eyes = g->answer ? &SPR_EYES_RIGHT : &SPR_EYES_LEFT;
        mouth = g->last_ok ? &SPR_MOUTH_OPEN : &SPR_MOUTH_FROWN;
        msg = g->last_ok ? "YES! Same way" : "NO... wrong way";
        if (g->answer) {
            gfx_bitmap_scaled(104, 22, SPR_ARROW_RIGHT.data, SPR_ARROW_RIGHT.w, SPR_ARROW_RIGHT.h, 2, GFX_SET);
        } else {
            gfx_bitmap_scaled(14, 22, SPR_ARROW_LEFT.data, SPR_ARROW_LEFT.w, SPR_ARROW_LEFT.h, 2, GFX_SET);
        }
    } else if (g->phase == GAME_PHASE_END) {
        eyes = g->won ? &SPR_EYES_HAPPY : &SPR_EYES_SAD;
        mouth = g->won ? &SPR_MOUTH_OPEN : &SPR_MOUTH_FROWN;
        msg = g->won ? "You win! MOOD+" : "Try again...";
    } else {
        spr(&SPR_ARROW_LEFT, 18, 28);
        spr(&SPR_ARROW_RIGHT, 106, 28);
    }
    mini_pet(m, 48, 16, eyes, mouth);
    gfx_text_center(BOTTOM_Y, msg, 1, GFX_SET);
}

static void draw_game_react(const ui_model_t *m)
{
    const game_state_t *g = &m->game;
    char buf[32];
    snprintf(buf, sizeof(buf), "%u/%u", (unsigned)(g->round + (g->phase == GAME_PHASE_END ? 0 : 1)), (unsigned)GAME_REACT_ROUNDS);
    draw_title("REACTION", buf);
    if (g->best_ms && g->phase != GAME_PHASE_END) {
        snprintf(buf, sizeof(buf), "BEST %lu", (unsigned long)g->best_ms);
        gfx_text(SAFE_L, 12, buf, 1, GFX_SET);
    }
    switch (g->phase) {
    case GAME_PHASE_WAIT:
        mini_pet(m, 48, 16, &SPR_EYES_OPEN, &SPR_MOUTH_FLAT);
        gfx_text_center(BOTTOM_Y, "Wait for \"!\"...", 1, GFX_SET);
        break;
    case GAME_PHASE_GO:
        gfx_fill_rect(SAFE_L, 12, SAFE_W, 40, GFX_SET);
        gfx_text_center(18, "!", 4, GFX_CLEAR);
        gfx_text_center(BOTTOM_Y, "PRESS OK!", 1, GFX_SET);
        break;
    case GAME_PHASE_SHOW:
        if (g->last_ok) {
            snprintf(buf, sizeof(buf), "%lu ms", (unsigned long)g->last_ms);
            gfx_text_center(24, buf, 2, GFX_SET);
            gfx_text_center(BOTTOM_Y, g->last_ms <= GAME_REACT_WIN_MS ? "Fast!" : "Slow...", 1, GFX_SET);
        } else {
            gfx_text_center(24, "TOO SOON", 2, GFX_SET);
            gfx_text_center(BOTTOM_Y, "Foul!", 1, GFX_SET);
        }
        break;
    case GAME_PHASE_END: {
        uint32_t avg = g->total_ms / GAME_REACT_ROUNDS;
        if (g->best_ms) {
            snprintf(buf, sizeof(buf), "AVG %lu BEST %lu", (unsigned long)avg, (unsigned long)g->best_ms);
        } else {
            snprintf(buf, sizeof(buf), "AVG %lu ms", (unsigned long)avg);
        }
        gfx_text_center(12, buf, 1, GFX_SET);
        mini_pet(m, 48, 21, g->won ? &SPR_EYES_HAPPY : &SPR_EYES_SAD, g->won ? &SPR_MOUTH_OPEN : &SPR_MOUTH_FROWN);
        gfx_text_center(BOTTOM_Y, g->won ? "You win! MOOD+" : "Try again...", 1, GFX_SET);
        break;
    }
    default:
        gfx_text_center(30, "Get ready", 1, GFX_SET);
        break;
    }
}

static const sprite_t *runner_sprite(const pet_t *p, int f)
{
    static const sprite_t *const baby[] = { &SPR_RUN_BABY0, &SPR_RUN_BABY1 };
    static const sprite_t *const sunny[] = { &SPR_RUN_SUNNY0, &SPR_RUN_SUNNY1 };
    static const sprite_t *const grumpy[] = { &SPR_RUN_GRUMPY0, &SPR_RUN_GRUMPY1 };
    static const sprite_t *const elder[] = { &SPR_RUN_ELDER0, &SPR_RUN_ELDER1 };
    if (p->stage == PET_STAGE_ELDER) {
        return elder[f];
    }
    if (p->stage == PET_STAGE_BABY) {
        return baby[f];
    }
    return p->form == PET_FORM_GRUMPY ? grumpy[f] : sunny[f];
}

/* 只畫在留白範圍內，障礙物會從右邊緣平順進場 */
static void spr_safe(const sprite_t *s, int x, int y)
{
    int stride = (s->w + 7) / 8;
    for (int j = 0; j < s->h; j++) {
        for (int i = 0; i < s->w; i++) {
            if (x + i >= SAFE_L && x + i < SAFE_R && (s->data[j * stride + (i >> 3)] & (0x80 >> (i & 7)))) {
                gfx_pixel(x + i, y + j, GFX_SET);
            }
        }
    }
}

static void draw_game_run(const ui_model_t *m)
{
    static const sprite_t *const obstacles[RUN_OBS_COUNT] = { &SPR_RUN_STONE, &SPR_RUN_POOP, &SPR_RUN_TALL };
    const game_state_t *g = &m->game;
    const run_game_t *r = &g->run;
    char buf[32];
    snprintf(buf, sizeof(buf), "%lu.%lus", (unsigned long)(r->elapsed_ms / 1000), (unsigned long)(r->elapsed_ms / 100 % 10));
    gfx_text(SAFE_L, SAFE_T, buf, 1, GFX_SET);
    if (g->best_ms) {
        snprintf(buf, sizeof(buf), "BEST %lu.%lu", (unsigned long)(g->best_ms / 1000), (unsigned long)(g->best_ms / 100 % 10));
        gfx_text_right(SAFE_R, SAFE_T, buf, 1, GFX_SET);
    }
    int scroll = (int)r->distance % 6;
    for (int x = SAFE_L - scroll; x < SAFE_R; x += 6) {
        for (int i = 0; i < 4; i++) {
            if (x + i >= SAFE_L && x + i < SAFE_R) {
                gfx_pixel(x + i, FLOOR_Y, GFX_SET);
            }
        }
    }
    for (int i = 0; i < RUN_MAX_OBSTACLES; i++) {
        const run_obstacle_t *o = &r->obs[i];
        if (o->active && o->kind < RUN_OBS_COUNT) {
            spr_safe(obstacles[o->kind], (int)o->x, FLOOR_Y - obstacles[o->kind]->h);
        }
    }
    int f = r->in_air ? 0 : (int)(r->distance / 8.0f) % 2;
    if (g->phase == GAME_PHASE_ASK) {
        f = (m->now_ms / 200) % 2;
    }
    const sprite_t *body = runner_sprite(&m->pet, f);
    int px = GAME_RUN_PET_X + ((g->phase == GAME_PHASE_SHOW && m->frame % 2) ? 1 : 0);
    int py = FLOOR_Y - body->h - (int)(r->height + 0.5f);
    spr(body, px, py);

    switch (g->phase) {
    case GAME_PHASE_ASK:
        gfx_text_center(18, "Hold = jump higher", 1, GFX_SET);
        gfx_text_center(BOTTOM_Y, "OK:jump  BACK:quit", 1, GFX_SET);
        break;
    case GAME_PHASE_GO:
        if (r->elapsed_ms < GAME_RUN_GOAL_MS) {
            gfx_rect(SAFE_L, BOTTOM_Y + 1, SAFE_W, 6, GFX_SET);
            gfx_fill_rect(SAFE_L + 2, BOTTOM_Y + 3, (int)(r->elapsed_ms * (SAFE_W - 4) / GAME_RUN_GOAL_MS), 2, GFX_SET);
        } else {
            gfx_text_center(BOTTOM_Y, "GOAL! Keep going", 1, GFX_SET);
        }
        break;
    case GAME_PHASE_SHOW: {
        const sprite_t *star = ((m->now_ms / 150) % 2) ? &SPR_STAR1 : &SPR_STAR0;
        spr(star, px + 18, py > 16 ? py - 3 : 13);
        gfx_text_center(BOTTOM_Y, "Ouch!", 1, GFX_SET);
        break;
    }
    default:
        snprintf(buf, sizeof(buf), "%lu.%lus", (unsigned long)(r->elapsed_ms / 1000), (unsigned long)(r->elapsed_ms / 100 % 10));
        gfx_text(44, 13, buf, 2, GFX_SET);
        if (g->new_best) {
            gfx_text(44, 30, "NEW BEST!", 1, GFX_SET);
        }
        gfx_text_center(BOTTOM_Y, g->won ? "You win! MOOD+" : "Try again...", 1, GFX_SET);
        break;
    }
}

static void stat_bar(int y, const char *label, float v)
{
    char buf[8];
    gfx_text(SAFE_L, y, label, 1, GFX_SET);
    gfx_rect(38, y, 66, 7, GFX_SET);
    int w = (int)(v * 62.0f / 100.0f + 0.5f);
    gfx_fill_rect(40, y + 2, w, 3, GFX_SET);
    snprintf(buf, sizeof(buf), "%3d", (int)(v + 0.5f));
    gfx_text_right(SAFE_R, y, buf, 1, GFX_SET);
}

static void draw_status(const ui_model_t *m)
{
    const pet_t *p = &m->pet;
    char buf[24];
    snprintf(buf, sizeof(buf), "%u/3", (unsigned)(m->status_page + 1));
    draw_title("STATUS", buf);
    if (m->status_page == 0) {
        static const char *labels[STAT_COUNT] = { "FULL", "MOOD", "CLEAN", "ENRGY", "HP" };
        for (int i = 0; i < STAT_COUNT; i++) {
            stat_bar(12 + i * 10, labels[i], p->stat[i]);
        }
    } else if (m->status_page == 1) {
        int y = 12;
        snprintf(buf, sizeof(buf), "Stage %s", pet_stage_name(p->stage));
        gfx_text(SAFE_L, y, buf, 1, GFX_SET);
        y += 8;
        snprintf(buf, sizeof(buf), "Form  %s", pet_form_name(p->form));
        gfx_text(SAFE_L, y, buf, 1, GFX_SET);
        y += 8;
        snprintf(buf, sizeof(buf), "Age   %lud %02luh %02lum", (unsigned long)(p->age_s / 86400), (unsigned long)((p->age_s / 3600) % 24), (unsigned long)((p->age_s / 60) % 60));
        gfx_text(SAFE_L, y, buf, 1, GFX_SET);
        y += 8;
        snprintf(buf, sizeof(buf), "Weight %ug%s", (unsigned)p->weight, p->weight > PET_FAT_WEIGHT ? " FAT" : "");
        gfx_text(SAFE_L, y, buf, 1, GFX_SET);
        y += 8;
        snprintf(buf, sizeof(buf), "Care %ld  Gen %u", (long)p->care, (unsigned)p->generation);
        gfx_text(SAFE_L, y, buf, 1, GFX_SET);
        y += 8;
        if (p->stage == PET_STAGE_DEAD) {
            snprintf(buf, sizeof(buf), "Cause %s", pet_death_name(p->death));
        } else {
            snprintf(buf, sizeof(buf), "%s%s%s", p->sick ? "SICK " : "", p->treat_s ? "TREAT " : "", p->asleep ? "SLEEP" : "");
            if (!buf[0]) {
                snprintf(buf, sizeof(buf), "Feeling fine");
            }
        }
        gfx_text(SAFE_L, y, buf, 1, GFX_SET);
    } else {
        const sensor_snapshot_t *s = &m->sensors;
        int y = 12;
        snprintf(buf, sizeof(buf), "Light %4dmV %s", s->light_mv_filtered, s->light_ok ? (s->dark ? "DARK" : "LIT") : "N/A");
        gfx_text(SAFE_L, y, buf, 1, GFX_SET);
        y += 8;
        if (s->mpu_ok) {
            snprintf(buf, sizeof(buf), "Temp %.1fC %s", (double)s->temp_c, s->upside_down ? "FLIP" : "UP");
        } else {
            snprintf(buf, sizeof(buf), "MPU6050 N/A");
        }
        gfx_text(SAFE_L, y, buf, 1, GFX_SET);
        y += 8;
        snprintf(buf, sizeof(buf), "Acc %+.1f %+.1f %+.1f", (double)s->ax, (double)s->ay, (double)s->az);
        gfx_text(SAFE_L, y, buf, 1, GFX_SET);
        y += 8;
        if (s->touch_ok) {
            snprintf(buf, sizeof(buf), "Touch %lu/%lu%s", (unsigned long)s->touch_value, (unsigned long)s->touch_threshold, s->touch_pressed ? "*" : "");
        } else {
            snprintf(buf, sizeof(buf), "Touch N/A");
        }
        gfx_text(SAFE_L, y, buf, 1, GFX_SET);
        y += 8;
        snprintf(buf, sizeof(buf), "Clap %lu Shake %lu", (unsigned long)s->claps, (unsigned long)s->shakes);
        gfx_text(SAFE_L, y, buf, 1, GFX_SET);
    }
}

static void draw_settings(const ui_model_t *m)
{
    draw_title("SETUP", NULL);
    char buf[24];
    static const char *VOL[] = { "MUTE", "LOW", "MID", "HIGH" };
    int first = m->settings_index > 4 ? m->settings_index - 4 : 0;
    for (int i = first; i < SET_COUNT && i < first + 5; i++) {
        int y = 12 + (i - first) * 10;
        switch (i) {
        case SET_VOLUME:
            snprintf(buf, sizeof(buf), "Volume    %s", VOL[m->volume > 3 ? 3 : m->volume]);
            break;
        case SET_BGM:
            snprintf(buf, sizeof(buf), "Music     %s", m->bgm ? "ON" : "OFF");
            break;
        case SET_VIBRATE:
            snprintf(buf, sizeof(buf), "Vibrate   %s", m->vibrate ? "ON" : "OFF");
            break;
        case SET_SPEED:
            snprintf(buf, sizeof(buf), "Speed     x%u", (unsigned)m->time_scale);
            break;
        case SET_LOWPOWER:
            snprintf(buf, sizeof(buf), "LowPower  %s", m->lowpower ? "ON" : "OFF");
            break;
        default:
            snprintf(buf, sizeof(buf), "New egg...");
            break;
        }
        if (i == m->settings_index) {
            gfx_fill_rect(SAFE_L, y - 1, SAFE_W, 10, GFX_SET);
            gfx_text(SAFE_L + 2, y, buf, 1, GFX_CLEAR);
        } else {
            gfx_text(SAFE_L + 2, y, buf, 1, GFX_SET);
        }
    }
}

static void draw_confirm(const ui_model_t *m)
{
    (void)m;
    draw_title("NEW EGG", NULL);
    spr(&SPR_EGG0, 48, 12);
    gfx_text_center(45, "Start over?", 1, GFX_SET);
    gfx_text_center(BOTTOM_Y, "OK:yes  BACK:no", 1, GFX_SET);
}

static void draw_boot(const ui_model_t *m)
{
    gfx_text(SAFE_L, SAFE_T, APP_NAME " v" APP_VERSION, 1, GFX_SET);
    gfx_hline(SAFE_L, TITLE_LINE_Y, SAFE_W, GFX_SET);
    for (int i = 0; i < m->boot.count && i < 6; i++) {
        gfx_text(SAFE_L, 12 + i * 8, m->boot.line[i], 1, GFX_SET);
    }
    spr(&SPR_BABY0, SAFE_R - 33, 20);
    spr(&SPR_EYES_HAPPY, SAFE_R - 33 + 9, 20 + 18);
    spr(&SPR_MOUTH_SMILE, SAFE_R - 33 + 12, 20 + 24);
}

void ui_render(const ui_model_t *m)
{
    gfx_clear();
    switch (m->screen) {
    case SCR_BOOT:
        draw_boot(m);
        break;
    case SCR_HOME:
        draw_home(m);
        break;
    case SCR_MENU:
        draw_menu(m);
        break;
    case SCR_FEED:
        draw_feed(m);
        break;
    case SCR_GAME_SELECT:
        draw_game_select(m);
        break;
    case SCR_GAME_GUESS:
        draw_game_guess(m);
        break;
    case SCR_GAME_REACT:
        draw_game_react(m);
        break;
    case SCR_GAME_RUN:
        draw_game_run(m);
        break;
    case SCR_STATUS:
        draw_status(m);
        break;
    case SCR_SETTINGS:
        draw_settings(m);
        break;
    case SCR_CONFIRM_RESET:
        draw_confirm(m);
        break;
    default:
        break;
    }
    if (m->screen != SCR_HOME && m->screen != SCR_BOOT && m->toast[0] && (int32_t)(m->toast_until_ms - m->now_ms) > 0) {
        draw_bottom_text(m->toast, true);
    }
}
