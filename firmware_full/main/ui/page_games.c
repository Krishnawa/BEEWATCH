/*
 * =============================================================================
 *  page_games.c  -  three mini games
 * =============================================================================
 *  Menu:   BTN2 short = next game, BTN2 long = play
 *
 *  BEE DASH     fly through the gaps in the honeycomb walls.
 *               BTN2 = flap. Hitting a wall or the edge ends the run.
 *  POLLEN TILT  tilt your wrist to steer the bee, collect pollen,
 *               avoid the wasps. 3 lives, 60 seconds.
 *  REFLEX       wait for green, then press BTN2 as fast as you can.
 *               5 rounds, your average reaction time in milliseconds.
 *
 *  In a game: BTN1 long = quit. Best scores are kept in flash.
 *  The game loop is an LVGL timer every 33 ms (about 30 frames per second).
 * =============================================================================
 */
#include "ui_priv.h"
#include "motion.h"
#include "buzzer.h"
#include "settings.h"

#include <math.h>
#include <stdlib.h>
#include "esp_random.h"
#include "esp_timer.h"

typedef enum { G_DASH, G_TILT, G_REFLEX, G_COUNT } game_t;
static const char *GAME_NAMES[G_COUNT] = { "Bee Dash", "Pollen Tilt", "Reflex" };
static const char *GAME_HELP[G_COUNT] = {
    "BTN2 = flap\nfly through the gaps",
    "tilt to steer\ncatch pollen, dodge wasps",
    "press BTN2 when\nthe screen turns green",
};

static lv_obj_t *s_scr, *s_menu, *s_play;
static lv_obj_t *s_m_name, *s_m_help, *s_m_best, *s_m_icon;
static int       s_sel;
static bool      s_playing;
static lv_timer_t *s_loop;
static uint16_t  s_best[G_COUNT];       /* Reflex: lower is better (ms) */

static int rnd(int lo, int hi) { return lo + (int)(esp_random() % (uint32_t)(hi - lo + 1)); }

static void load_scores(void)
{
    if (storage_load_blob("scores", s_best, sizeof(s_best)) != ESP_OK) {
        s_best[G_DASH] = s_best[G_TILT] = 0;
        s_best[G_REFLEX] = 9999;
    }
}

/* ======================= shared ============================================ */
static lv_obj_t *s_score_lbl;
static int s_score;

static void game_over(const char *line1, int score, bool better)
{
    s_playing = false;
    if (s_loop) {
        lv_timer_delete(s_loop);
        s_loop = NULL;
    }
    buzzer_play(TUNE_GAME_OVER);
    lv_obj_t *box = ui_box(s_play, 180, 110, 0x111318, 24);
    lv_obj_center(box);
    lv_obj_set_style_border_width(box, 2, 0);
    lv_obj_set_style_border_color(box, HEX(C_PURPLE), 0);
    ui_label(box, F20, C_TEXT, 0, -28, line1);
    char buf[40];
    snprintf(buf, sizeof(buf), "%d", score);
    ui_label(box, F28, C_HONEY, 0, 4, buf);
    ui_label(box, F12, better ? C_GREEN : C_MUTED, 0, 36,
             better ? "NEW BEST!   BTN2 again" : "BTN2 again   hold BTN1 quit");
    if (better) {
        storage_save_blob("scores", s_best, sizeof(s_best));
    }
}

/* ======================= BEE DASH ========================================== */
#define WALLS 2
static lv_obj_t *s_bee, *s_wall_top[WALLS], *s_wall_bot[WALLS];
static float s_by, s_vy;
static float s_wx[WALLS];
static int   s_gap_y[WALLS];
static bool  s_passed[WALLS];
#define BEE_X  (-50)
#define GAP_H  74
#define WALL_W 26

static lv_obj_t *make_bee(lv_obj_t *p)
{
    lv_obj_t *b = ui_dot(p, 20, 0xFACC15, 0, 0);
    lv_obj_t *stripe = ui_box(b, 4, 20, 0x111111, 0);
    lv_obj_center(stripe);
    lv_obj_t *wing = ui_dot(b, 9, 0xE0F2FE, 0, -8);
    lv_obj_set_style_bg_opa(wing, LV_OPA_80, 0);
    return b;
}

static void dash_place_wall(int i, float x)
{
    s_wx[i] = x;
    s_gap_y[i] = rnd(-50, 50);
    s_passed[i] = false;
    int top_h = 120 + s_gap_y[i] - GAP_H / 2;
    int bot_h = 120 - s_gap_y[i] - GAP_H / 2;
    lv_obj_set_size(s_wall_top[i], WALL_W, top_h > 0 ? top_h : 1);
    lv_obj_set_size(s_wall_bot[i], WALL_W, bot_h > 0 ? bot_h : 1);
}

static void dash_frame(lv_timer_t *t)
{
    (void)t;
    s_vy += 0.42f;
    if (s_vy > 7) s_vy = 7;
    s_by += s_vy;
    lv_obj_align(s_bee, LV_ALIGN_CENTER, BEE_X, (int)s_by);

    float speed = 2.4f + s_score * 0.06f;
    for (int i = 0; i < WALLS; i++) {
        s_wx[i] -= speed;
        if (s_wx[i] < -140) {
            dash_place_wall(i, s_wx[(i + 1) % WALLS] + 140);
        }
        lv_obj_align(s_wall_top[i], LV_ALIGN_TOP_MID, (int)s_wx[i], 0);
        lv_obj_align(s_wall_bot[i], LV_ALIGN_BOTTOM_MID, (int)s_wx[i], 0);

        /* collision: bee (radius 10) against this wall */
        if (fabsf(s_wx[i] - BEE_X) < WALL_W / 2 + 9) {
            if (s_by - 9 < s_gap_y[i] - GAP_H / 2 || s_by + 9 > s_gap_y[i] + GAP_H / 2) {
                bool better = s_score > s_best[G_DASH];
                if (better) s_best[G_DASH] = (uint16_t)s_score;
                game_over("Bonk!", s_score, better);
                return;
            }
        }
        if (!s_passed[i] && s_wx[i] < BEE_X - WALL_W / 2) {
            s_passed[i] = true;
            s_score++;
            buzzer_play(TUNE_SCORE);
            lv_label_set_text_fmt(s_score_lbl, "%d", s_score);
        }
    }
    /* the round screen: leaving the circle ends the run */
    if (sqrtf((float)(BEE_X * BEE_X) + s_by * s_by) > 108) {
        bool better = s_score > s_best[G_DASH];
        if (better) s_best[G_DASH] = (uint16_t)s_score;
        game_over("Out!", s_score, better);
    }
}

static void dash_start(void)
{
    lv_obj_set_style_bg_color(s_play, HEX(0x0B1020), 0);
    for (int i = 0; i < WALLS; i++) {
        s_wall_top[i] = ui_box(s_play, WALL_W, 10, 0xD97706, 6);
        s_wall_bot[i] = ui_box(s_play, WALL_W, 10, 0xD97706, 6);
        lv_obj_set_style_border_width(s_wall_top[i], 2, 0);
        lv_obj_set_style_border_width(s_wall_bot[i], 2, 0);
        lv_obj_set_style_border_color(s_wall_top[i], HEX(0xFBBF24), 0);
        lv_obj_set_style_border_color(s_wall_bot[i], HEX(0xFBBF24), 0);
        dash_place_wall(i, 130 + i * 140);
    }
    s_bee = make_bee(s_play);
    s_by = 0;
    s_vy = -3;
    s_score_lbl = ui_label(s_play, F28, C_TEXT, 0, -90, "0");
    s_loop = lv_timer_create(dash_frame, 33, NULL);
}

/* ======================= POLLEN TILT ======================================= */
#define WASPS 3
static lv_obj_t *s_pollen, *s_wasp[WASPS], *s_lives_lbl, *s_time_arc;
static float s_tx, s_ty, s_wxp[WASPS], s_wyp[WASPS], s_wvx[WASPS], s_wvy[WASPS];
static int   s_px, s_py, s_lives;
static int64_t s_t_end, s_hurt_until;

static void tilt_new_pollen(void)
{
    float a = (float)rnd(0, 359) * 3.14159f / 180.0f;
    float r = (float)rnd(10, 85);
    s_px = (int)(r * cosf(a));
    s_py = (int)(r * sinf(a));
    lv_obj_align(s_pollen, LV_ALIGN_CENTER, s_px, s_py);
}

static void tilt_end(void)
{
    bool better = s_score > s_best[G_TILT];
    if (better) s_best[G_TILT] = (uint16_t)s_score;
    game_over(s_lives > 0 ? "Time!" : "Stung!", s_score, better);
}

static void tilt_frame(lv_timer_t *t)
{
    (void)t;
    int64_t now = esp_timer_get_time() / 1000;
    motion_sample_t m;
    motion_get(&m);
    /* tilt -> speed: 1 degree ~ 0.12 px per frame */
    s_tx += -m.pitch * 0.12f;
    s_ty += m.roll * 0.12f;
    float d = sqrtf(s_tx * s_tx + s_ty * s_ty);
    if (d > 100) { s_tx *= 100 / d; s_ty *= 100 / d; }
    lv_obj_align(s_bee, LV_ALIGN_CENTER, (int)s_tx, (int)s_ty);

    if (fabsf(s_tx - s_px) < 14 && fabsf(s_ty - s_py) < 14) {
        s_score++;
        buzzer_play(TUNE_SCORE);
        lv_label_set_text_fmt(s_score_lbl, "%d", s_score);
        tilt_new_pollen();
    }
    for (int i = 0; i < WASPS; i++) {
        s_wxp[i] += s_wvx[i];
        s_wyp[i] += s_wvy[i];
        float wd = sqrtf(s_wxp[i] * s_wxp[i] + s_wyp[i] * s_wyp[i]);
        if (wd > 100) {                            /* bounce off the rim */
            float nx = s_wxp[i] / wd, ny = s_wyp[i] / wd;
            float dot = s_wvx[i] * nx + s_wvy[i] * ny;
            s_wvx[i] -= 2 * dot * nx;
            s_wvy[i] -= 2 * dot * ny;
            s_wxp[i] = nx * 99;
            s_wyp[i] = ny * 99;
        }
        lv_obj_align(s_wasp[i], LV_ALIGN_CENTER, (int)s_wxp[i], (int)s_wyp[i]);
        if (now > s_hurt_until && fabsf(s_tx - s_wxp[i]) < 15 && fabsf(s_ty - s_wyp[i]) < 15) {
            s_lives--;
            s_hurt_until = now + 1500;                /* 1.5 s of safety */
            buzzer_play(TUNE_ERROR);
            lv_label_set_text_fmt(s_lives_lbl, "%.*s", s_lives * 3, LV_SYMBOL_OK LV_SYMBOL_OK LV_SYMBOL_OK);
            if (s_lives <= 0) {
                tilt_end();
                return;
            }
        }
    }
    lv_obj_set_style_bg_opa(s_bee, (now < s_hurt_until && (now / 120) % 2) ? LV_OPA_30 : LV_OPA_COVER, 0);
    int64_t left = s_t_end - now;
    lv_arc_set_value(s_time_arc, (int)(left > 0 ? left / 100 : 0));
    if (left <= 0) {
        tilt_end();
    }
}

static void tilt_start(void)
{
    lv_obj_set_style_bg_color(s_play, HEX(0x0A1A0F), 0);
    s_time_arc = ui_ring(s_play, 236, 5, C_GREEN, C_DIM, 600);
    s_pollen = ui_dot(s_play, 14, 0xFDE047, 0, 0);
    lv_obj_set_style_shadow_width(s_pollen, 10, 0);
    lv_obj_set_style_shadow_color(s_pollen, HEX(0xFDE047), 0);
    for (int i = 0; i < WASPS; i++) {
        s_wasp[i] = ui_dot(s_play, 16, C_RED, 0, 0);
        lv_obj_set_style_border_width(s_wasp[i], 3, 0);
        lv_obj_set_style_border_color(s_wasp[i], HEX(0x111111), 0);
        float a = (float)rnd(0, 359) * 3.14159f / 180.0f;
        s_wxp[i] = 70 * cosf(a);
        s_wyp[i] = 70 * sinf(a);
        s_wvx[i] = (float)rnd(-20, 20) / 10.0f + 0.5f;
        s_wvy[i] = (float)rnd(-20, 20) / 10.0f - 0.5f;
    }
    s_bee = make_bee(s_play);
    s_tx = s_ty = 0;
    s_lives = 3;
    s_hurt_until = 0;
    s_score_lbl = ui_label(s_play, F24, C_TEXT, 0, -86, "0");
    s_lives_lbl = ui_label(s_play, F14, C_GREEN, 0, 88, LV_SYMBOL_OK LV_SYMBOL_OK LV_SYMBOL_OK);
    tilt_new_pollen();
    s_t_end = esp_timer_get_time() / 1000 + 60000;
    s_loop = lv_timer_create(tilt_frame, 33, NULL);
}

/* ======================= REFLEX ============================================ */
typedef enum { R_WAIT, R_GO, R_SHOW } rstate_t;
static rstate_t s_rs;
static int64_t  s_r_at;            /* when GO happens / happened (ms) */
static int      s_round, s_sum;
static lv_obj_t *s_r_big, *s_r_small;

static void reflex_arm(void)
{
    s_rs = R_WAIT;
    s_r_at = esp_timer_get_time() / 1000 + rnd(1500, 4000);
    lv_obj_set_style_bg_color(s_play, HEX(0x1F1F23), 0);
    lv_label_set_text(s_r_big, "wait...");
    lv_label_set_text_fmt(s_r_small, "round %d / 5", s_round + 1);
}

static void reflex_frame(lv_timer_t *t)
{
    (void)t;
    int64_t now = esp_timer_get_time() / 1000;
    if (s_rs == R_WAIT && now >= s_r_at) {
        s_rs = R_GO;
        s_r_at = now;
        lv_obj_set_style_bg_color(s_play, HEX(0x15803D), 0);
        lv_label_set_text(s_r_big, "PRESS!");
        buzzer_beep(2700, 40);
    } else if (s_rs == R_SHOW && now >= s_r_at) {
        if (s_round >= 5) {
            int avg = s_sum / 5;
            bool better = avg < s_best[G_REFLEX];
            if (better) s_best[G_REFLEX] = (uint16_t)avg;
            game_over("Average ms", avg, better);
            return;
        }
        reflex_arm();
    }
}

static void reflex_press(void)
{
    int64_t now = esp_timer_get_time() / 1000;
    if (s_rs == R_WAIT) {
        lv_label_set_text(s_r_big, "Too soon!");
        lv_obj_set_style_bg_color(s_play, HEX(0x7F1D1D), 0);
        buzzer_play(TUNE_ERROR);
        s_rs = R_SHOW;
        s_r_at = now + 1200;          /* this round does not count: retry */
    } else if (s_rs == R_GO) {
        int ms = (int)(now - s_r_at);
        s_sum += ms;
        s_round++;
        lv_label_set_text_fmt(s_r_big, "%d ms", ms);
        lv_obj_set_style_bg_color(s_play, HEX(0x1E3A8A), 0);
        s_rs = R_SHOW;
        s_r_at = now + 1200;
    }
}

static void reflex_start(void)
{
    s_round = 0;
    s_sum = 0;
    s_r_big = ui_label(s_play, F36, C_TEXT, 0, -6, "");
    s_r_small = ui_label(s_play, F14, C_MUTED, 0, 40, "");
    reflex_arm();
    s_loop = lv_timer_create(reflex_frame, 10, NULL);
}

/* ======================= menu + page ======================================= */
static void menu_refresh(void)
{
    static const char *ICONS[G_COUNT] = { LV_SYMBOL_UP, LV_SYMBOL_SHUFFLE, LV_SYMBOL_CHARGE };
    lv_label_set_text(s_m_icon, ICONS[s_sel]);
    lv_label_set_text(s_m_name, GAME_NAMES[s_sel]);
    lv_label_set_text(s_m_help, GAME_HELP[s_sel]);
    if (s_sel == G_REFLEX) {
        if (s_best[G_REFLEX] < 9999) lv_label_set_text_fmt(s_m_best, "best %u ms", s_best[G_REFLEX]);
        else lv_label_set_text(s_m_best, "no best yet");
    } else {
        lv_label_set_text_fmt(s_m_best, "best %u", s_best[s_sel]);
    }
}

static void build(lv_obj_t *scr)
{
    s_scr = scr;
    load_scores();
    s_menu = ui_box(scr, 240, 240, C_BG, 120);
    lv_obj_center(s_menu);
    ui_ring(s_menu, 232, 6, C_PURPLE, C_DIM, 1);
    ui_label(s_menu, F14, C_MUTED, 0, -88, "GAMES");
    s_m_icon = ui_label(s_menu, F28, C_PURPLE, 0, -56, "");
    s_m_name = ui_label(s_menu, F28, C_TEXT, 0, -20, "");
    s_m_help = ui_label(s_menu, F14, C_MUTED, 0, 20, "");
    s_m_best = ui_label(s_menu, F16, C_HONEY, 0, 58, "");
    ui_label(s_menu, F12, C_MUTED, 0, 84, "BTN2 next   hold BTN2 play");

    s_play = ui_box(scr, 240, 240, C_BG, 120);
    lv_obj_center(s_play);
    lv_obj_set_hidden(s_play, true);
    menu_refresh();
}

static void start_game(void)
{
    lv_obj_clean(s_play);
    lv_obj_set_hidden(s_play, false);
    lv_obj_set_hidden(s_menu, true);
    s_score = 0;
    s_playing = true;
    ui_capture_buttons(true);
    switch (s_sel) {
    case G_DASH:   dash_start(); break;
    case G_TILT:   tilt_start(); break;
    case G_REFLEX: reflex_start(); break;
    }
}

static void quit_game(void)
{
    s_playing = false;
    if (s_loop) {
        lv_timer_delete(s_loop);
        s_loop = NULL;
    }
    lv_obj_clean(s_play);
    lv_obj_set_hidden(s_play, true);
    lv_obj_set_hidden(s_menu, false);
    ui_capture_buttons(false);
    menu_refresh();
}

static bool in_game(void) { return !lv_obj_is_hidden(s_play); }

static bool button(button_id_t b, button_event_type_t t)
{
    if (!in_game()) {
        if (b != BTN_2) return false;
        if (t == BTN_EVT_SHORT) { s_sel = (s_sel + 1) % G_COUNT; menu_refresh(); return true; }
        if (t == BTN_EVT_LONG)  { start_game(); return true; }
        return false;
    }
    /* in a game (buttons are captured) */
    if (b == BTN_1 && t == BTN_EVT_LONG) {
        quit_game();
        return true;
    }
    if (b == BTN_2 && t == BTN_EVT_DOWN) {
        if (!s_playing) {
            start_game();                              /* game over: again */
        } else if (s_sel == G_DASH) {
            s_vy = -5.6f;                              /* flap */
            buzzer_beep(2093, 15);
        } else if (s_sel == G_REFLEX) {
            reflex_press();
        }
    }
    return true;
}

static void leave(void)
{
    if (in_game()) {
        quit_game();
    }
}

static bool awake(void) { return s_playing; }

const ui_page_t page_games = {
    .title = "Games", .icon = LV_SYMBOL_PLAY,
    .build = build, .leave = leave, .button = button, .awake = awake,
};
