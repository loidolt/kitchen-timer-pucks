// Direction B, "Big Type" (chosen 2026-11-27; mockups: docs/ui.md).
//
// Condensed digits fill the width. While running, a tinted tide sinks with the time
// left. The alarm turns the whole screen the puck's colour. Touch locks as soon as a timer
// runs; swipe up from the bottom edge to unlock. One screen object tree; ui_update() switches
// what is visible by mode.

#include <stdio.h>
#include <string.h>

#include "kt/format.h"
#include "lvgl.h"
#include "ui.h"

LV_FONT_DECLARE(kt_digits_168);
LV_FONT_DECLARE(kt_digits_150);
LV_FONT_DECLARE(kt_digits_56);
LV_FONT_DECLARE(kt_text_34);
LV_FONT_DECLARE(kt_text_26);
LV_FONT_DECLARE(kt_text_22);

#define W 368
#define H 448
#define MINUS "\xE2\x88\x92"  // U+2212, a real minus sign

#define DRUM_STEP_PX 36        // finger travel per dial detent
#define UNLOCK_SWIPE_PX 70     // swipe-up distance that unlocks
#define UNLOCK_ZONE_Y 330      // the swipe must start below this line
#define UNLOCK_HOLD_MS 8000    // after unlocking or touching, stays live this long
#define HINT_LIT_MS 1500       // a touch on the locked screen lights the unlock hint
#define ALARM_GUARD_MS 400     // the alarm ignores touch at first: a finger may be on its way
#define HEADER_H 50            // puck number and status line; the tide stays below it

// Four text levels and two surfaces. Each means one thing.
#define C_TEXT 0xFFFFFF     // the time, button labels
#define C_DIM 0xB0B0B0      // secondary: status line, paused time, quiet buttons
#define C_HINT 0x8A8A8A     // hints and small print
#define C_GHOST 0x6A6A6A    // the drum's neighbouring values
#define C_CHIP 0x1E1E1E     // filled surface
#define C_OUTLINE 0x4A4A4A  // outlined surface
#define C_WARN 0xFF6B6B

typedef enum { M_NONE = -1, M_READY, M_RUN_LOCKED, M_RUN_LIVE, M_PAUSED, M_ALARM, M_DOCK, M_OFF, M_SETTINGS } mode_t;

static lv_obj_t *s_root, *s_tide, *s_id, *s_hdr, *s_ghost_hi, *s_digits, *s_ghost_lo, *s_drum;
static lv_obj_t *s_chips, *s_start, *s_unlock_hint, *s_unlock_bar;
static lv_obj_t *s_primary, *s_primary_lbl, *s_secondary, *s_secondary_lbl;
static lv_obj_t *s_pair, *s_pair_btn[2], *s_pair_lbl[2], *s_dismiss, *s_dismiss_lbl;
static lv_obj_t *s_dock_num, *s_dock_batt, *s_shield;
static lv_obj_t *s_set_info, *s_set_row[APP_SET_COUNT], *s_set_val[APP_SET_COUNT], *s_set_done;
static lv_obj_t *s_banner, *s_banner_lbl;

static mode_t s_mode = M_NONE;
static uint32_t s_accent;
static uint32_t s_live_until;  // lv tick ms; running touch is live until then
static int32_t s_drum_last_y, s_drum_travel;  // travel in px x4 (gain)
static uint32_t s_drum_last_ms;
static int32_t s_shield_y0;
static bool s_shield_tracking;
static char s_cache[6 + APP_SET_COUNT][48];
#define CACHE_SLOTS (sizeof s_cache / sizeof s_cache[0])
// Last colours written by ui_update(). LVGL repaints an object on every style write, even
// when the value is unchanged, so anything set per tick goes through these.
#define NO_COLOR 0xFFFFFFFFu
static uint32_t s_hdr_color, s_banner_color;
static int s_blink;
static int s_digits_small, s_alarm_tight, s_hint_lit;  // -1 = not applied yet
static uint32_t s_alarm_since, s_hint_until;
static bool s_wake_only;  // ready screen lit only for another puck's banner: touch just wakes

// ---- small helpers ----------------------------------------------------------------

static bool tick_before(uint32_t a, uint32_t b) { return (int32_t)(a - b) < 0; }

static void set_text(lv_obj_t *l, int slot, const char *text)
{
    if (strcmp(s_cache[slot], text) == 0) return;
    snprintf(s_cache[slot], sizeof s_cache[slot], "%s", text);
    lv_label_set_text(l, text);
}

static void hdr_color(uint32_t rgb)
{
    if (rgb == s_hdr_color) return;
    s_hdr_color = rgb;
    lv_obj_set_style_text_color(s_hdr, lv_color_hex(rgb), 0);
}

static lv_obj_t *label(lv_obj_t *parent, const lv_font_t *font, uint32_t color)
{
    lv_obj_t *l = lv_label_create(parent);
    lv_obj_set_style_text_font(l, font, 0);
    lv_obj_set_style_text_color(l, lv_color_hex(color), 0);
    lv_label_set_text(l, "");
    return l;
}

static lv_obj_t *box(lv_obj_t *parent)
{
    lv_obj_t *o = lv_obj_create(parent);
    lv_obj_remove_style_all(o);
    lv_obj_set_scrollable(o, false);
    return o;
}

static lv_obj_t *button(lv_obj_t *parent, int32_t x, int32_t y, int32_t w, int32_t h, const lv_font_t *font,
                        lv_obj_t **lbl_out)
{
    lv_obj_t *b = lv_button_create(parent);
    lv_obj_remove_style_all(b);
    lv_obj_set_pos(b, x, y);
    lv_obj_set_size(b, w, h);
    lv_obj_set_style_radius(b, 18, 0);
    lv_obj_set_style_bg_opa(b, LV_OPA_COVER, 0);
    lv_obj_t *l = lv_label_create(b);
    lv_obj_set_style_text_font(l, font, 0);
    lv_obj_center(l);
    if (lbl_out) *lbl_out = l;
    return b;
}

static void style_filled(lv_obj_t *b, lv_obj_t *l, uint32_t bg, uint32_t fg)
{
    lv_obj_set_style_bg_opa(b, LV_OPA_COVER, 0);
    lv_obj_set_style_bg_color(b, lv_color_hex(bg), 0);
    lv_obj_set_style_border_width(b, 0, 0);
    lv_obj_set_style_text_color(l, lv_color_hex(fg), 0);
}

static void style_outline(lv_obj_t *b, lv_obj_t *l, uint32_t border, uint32_t fg)
{
    lv_obj_set_style_bg_opa(b, LV_OPA_TRANSP, 0);
    lv_obj_set_style_border_width(b, 3, 0);
    lv_obj_set_style_border_color(b, lv_color_hex(border), 0);
    lv_obj_set_style_text_color(l, lv_color_hex(fg), 0);
}

static void show(lv_obj_t *o, bool on) { lv_obj_set_hidden(o, !on); }

static void click_tick(void)
{
    const hal_note_t n = {2400, 6};
    hal_audio_play(&n, 1, 12);  // a faint detent click under the finger
}

static void keep_live(void) { s_live_until = lv_tick_get() + UNLOCK_HOLD_MS; }

// ---- input handlers ---------------------------------------------------------------

static void ensure_setting(void)
{
    const kt_state_t st = app_timer()->state;
    if (st == KT_STATE_IDLE || st == KT_STATE_DISMISSED) app_send(KT_EV_EDIT, 0);
}

static void drum_cb(lv_event_t *e)
{
    const lv_event_code_t code = lv_event_get_code(e);
    lv_point_t p;
    lv_indev_get_point(lv_indev_active(), &p);
    const uint32_t now = lv_tick_get();
    if (code == LV_EVENT_PRESSED) {
        ensure_setting();
        s_drum_last_y = p.y;
        s_drum_last_ms = now;
        s_drum_travel = 0;
        return;
    }
    if (code != LV_EVENT_PRESSING) return;

    // Pointer acceleration: slow drags move one detent per DRUM_STEP_PX for fine control,
    // fast swipes count up to 4x, so 5 min -> 3 h is a few flicks, not metres of finger.
    // Swipe up = more: the list follows the finger and larger values sit below.
    const int32_t dy = s_drum_last_y - p.y;
    const uint32_t dt = now - s_drum_last_ms;
    if (dy == 0 || dt == 0) return;
    s_drum_last_y = p.y;
    s_drum_last_ms = now;
    const int32_t speed_x100 = (dy < 0 ? -dy : dy) * 100 / (int32_t)dt;  // px/ms x100
    int32_t gain_x4 = 4 + (speed_x100 > 40 ? (speed_x100 - 40) * 12 / 100 : 0);  // 1x..4x
    if (gain_x4 > 16) gain_x4 = 16;
    s_drum_travel += dy * gain_x4;

    const int32_t detent = DRUM_STEP_PX * 4;
    int32_t steps = s_drum_travel / detent;
    if (steps == 0) return;
    s_drum_travel -= steps * detent;
    int32_t v = app_timer()->set_s;
    for (int32_t i = 0; i < (steps > 0 ? steps : -steps); i++) v = kt_dial_step(v, steps > 0 ? +1 : -1);
    if (v < 1) v = kt_dial_step(0, +1);
    click_tick();
    app_send(KT_EV_SET_DURATION, v);
}

static const int32_t k_presets[6] = {60, 180, 300, 600, 900, 1800};

static void chip_cb(lv_event_t *e)
{
    const int32_t s = (int32_t)(intptr_t)lv_event_get_user_data(e);
    ensure_setting();
    app_send(KT_EV_SET_DURATION, s);
}

static void start_cb(lv_event_t *e)
{
    (void)e;
    // Locked at once, as after a start with PWR: nothing tappable may sit under the finger
    // that just pressed START (a tap that registers twice would add time).
    s_live_until = lv_tick_get();
    app_start_ready();
}

static void primary_cb(lv_event_t *e)
{
    (void)e;
    keep_live();
    if (s_mode == M_PAUSED) app_send(KT_EV_RESUME, 0);
    else if (s_mode == M_RUN_LIVE) app_send(KT_EV_PAUSE, 0);
}

static void cancel_cb(lv_event_t *e)
{
    (void)e;
    app_send(KT_EV_CANCEL, 0);
}

static bool alarm_guarded(void)
{
    return s_mode == M_ALARM && lv_tick_get() - s_alarm_since < ALARM_GUARD_MS;
}

static void pair_cb(lv_event_t *e)
{
    if (alarm_guarded()) return;
    keep_live();
    app_send(KT_EV_ADD_TIME, (int32_t)(intptr_t)lv_event_get_user_data(e));
}

static void dismiss_cb(lv_event_t *e)
{
    (void)e;
    if (alarm_guarded()) return;
    app_send(KT_EV_DISMISS, 0);
}

static void setting_cb(lv_event_t *e)
{
    app_settings_cycle((app_setting_t)(intptr_t)lv_event_get_user_data(e));
}

static void settings_done_cb(lv_event_t *e)
{
    (void)e;
    app_settings_close();
}

// The shield sits on the top layer and eats touches: on a dark/dock screen a touch only
// wakes it; on a locked running screen only a swipe up from the bottom unlocks.
static void shield_cb(lv_event_t *e)
{
    const lv_event_code_t code = lv_event_get_code(e);
    lv_point_t p;
    lv_indev_get_point(lv_indev_active(), &p);
    if (s_mode == M_DOCK || s_mode == M_OFF || s_wake_only) {
        if (code == LV_EVENT_PRESSED) app_wake();
        return;
    }
    if (code == LV_EVENT_PRESSED) {
        s_hint_until = lv_tick_get() + HINT_LIT_MS;  // "I felt that: this is how"
        s_shield_y0 = p.y;
        s_shield_tracking = p.y >= UNLOCK_ZONE_Y;
    } else if (code == LV_EVENT_PRESSING && s_shield_tracking && s_shield_y0 - p.y >= UNLOCK_SWIPE_PX) {
        s_shield_tracking = false;
        keep_live();
        click_tick();
        app_wake();
    }
}

// ---- building ---------------------------------------------------------------------

static void build(const app_view_t *v)
{
    s_accent = v->puck->accent_rgb;

    // The pixel shift moves s_root by a few px: what shows behind it must be black too.
    lv_obj_set_style_bg_color(lv_screen_active(), lv_color_black(), 0);
    lv_obj_set_style_bg_opa(lv_screen_active(), LV_OPA_COVER, 0);
    lv_obj_set_scrollable(lv_screen_active(), false);

    s_root = box(lv_screen_active());
    lv_obj_set_size(s_root, W, H);
    lv_obj_set_style_bg_opa(s_root, LV_OPA_COVER, 0);
    lv_obj_set_style_bg_color(s_root, lv_color_black(), 0);

    s_tide = box(s_root);
    lv_obj_set_width(s_tide, W);
    lv_obj_set_style_bg_opa(s_tide, LV_OPA_COVER, 0);
    lv_obj_set_style_border_side(s_tide, LV_BORDER_SIDE_TOP, 0);
    lv_obj_set_style_border_width(s_tide, 3, 0);

    s_id = label(s_root, &kt_text_34, s_accent);
    lv_obj_set_pos(s_id, 22, 10);
    lv_label_set_text_fmt(s_id, "%d", v->puck->id);

    s_hdr = label(s_root, &kt_text_26, C_DIM);
    lv_obj_align(s_hdr, LV_ALIGN_TOP_RIGHT, -22, 18);

    s_ghost_hi = label(s_root, &kt_digits_56, C_GHOST);
    s_digits = label(s_root, &kt_digits_168, C_TEXT);
    lv_obj_set_style_text_letter_space(s_digits, -2, 0);
    s_ghost_lo = label(s_root, &kt_digits_56, C_GHOST);

    s_drum = box(s_root);  // invisible drag zone over the ready-screen digits
    lv_obj_set_pos(s_drum, 0, HEADER_H);
    lv_obj_set_size(s_drum, W, 236);
    lv_obj_set_clickable(s_drum, true);
    lv_obj_add_event_cb(s_drum, drum_cb, LV_EVENT_PRESSED, NULL);
    lv_obj_add_event_cb(s_drum, drum_cb, LV_EVENT_PRESSING, NULL);

    s_chips = box(s_root);
    lv_obj_set_pos(s_chips, 16, 292);
    lv_obj_set_size(s_chips, W - 32, 58);
    lv_obj_set_flex_flow(s_chips, LV_FLEX_FLOW_ROW);
    lv_obj_set_style_pad_column(s_chips, 6, 0);
    static const char *names[6] = {"1", "3", "5", "10", "15", "30"};
    for (int i = 0; i < 6; i++) {
        lv_obj_t *l;
        lv_obj_t *b = button(s_chips, 0, 0, 51, 58, &kt_text_34, &l);
        lv_obj_set_style_radius(b, 12, 0);
        lv_obj_set_press_lock(b, false);  // a swipe that slides off does not fire it
        style_filled(b, l, C_CHIP, C_TEXT);
        lv_label_set_text(l, names[i]);
        lv_obj_add_event_cb(b, chip_cb, LV_EVENT_CLICKED, (void *)(intptr_t)k_presets[i]);
    }

    lv_obj_t *sl;
    s_start = button(s_root, 16, 360, W - 32, 78, &kt_text_34, &sl);
    lv_obj_set_style_radius(s_start, 18, 0);
    lv_obj_set_press_lock(s_start, false);
    style_filled(s_start, sl, s_accent, 0x000000);
    lv_label_set_text(sl, "START");
    lv_obj_add_event_cb(s_start, start_cb, LV_EVENT_CLICKED, NULL);

    s_unlock_hint = label(s_root, &kt_text_22, C_DIM);
    lv_label_set_text(s_unlock_hint, "swipe up to unlock");
    lv_obj_align(s_unlock_hint, LV_ALIGN_TOP_MID, 0, 380);
    s_unlock_bar = box(s_root);
    lv_obj_set_size(s_unlock_bar, 64, 6);
    lv_obj_set_pos(s_unlock_bar, (W - 64) / 2, 416);
    lv_obj_set_style_radius(s_unlock_bar, 3, 0);
    lv_obj_set_style_bg_opa(s_unlock_bar, LV_OPA_COVER, 0);

    s_primary = button(s_root, 16, 284, W - 32, 76, &kt_text_34, &s_primary_lbl);
    lv_obj_add_event_cb(s_primary, primary_cb, LV_EVENT_CLICKED, NULL);
    s_secondary = button(s_root, 16, 372, W - 32, 60, &kt_text_34, &s_secondary_lbl);
    lv_label_set_text(s_secondary_lbl, "HOLD TO CANCEL");
    lv_obj_add_event_cb(s_secondary, cancel_cb, LV_EVENT_LONG_PRESSED, NULL);

    s_pair = box(s_root);
    lv_obj_set_size(s_pair, W - 32, 70);
    for (int i = 0; i < 2; i++) {
        s_pair_btn[i] = button(s_pair, i * ((W - 32) / 2 + 5), 0, (W - 32) / 2 - 5, 70, &kt_text_34, &s_pair_lbl[i]);
        lv_label_set_text(s_pair_lbl[i], i == 0 ? "+1 MIN" : "+5 MIN");
        lv_obj_add_event_cb(s_pair_btn[i], pair_cb, LV_EVENT_CLICKED, (void *)(intptr_t)(i == 0 ? 60 : 300));
    }

    s_dismiss = button(s_root, 16, 306, W - 32, 126, &kt_text_34, &s_dismiss_lbl);
    lv_obj_set_style_radius(s_dismiss, 22, 0);
    lv_obj_set_style_transform_scale(s_dismiss_lbl, 340, 0);  // ~45 px from the 34 px font
    lv_obj_set_style_transform_pivot_x(s_dismiss_lbl, lv_pct(50), 0);
    lv_obj_set_style_transform_pivot_y(s_dismiss_lbl, lv_pct(50), 0);
    style_filled(s_dismiss, s_dismiss_lbl, 0x000000, s_accent);
    lv_label_set_text(s_dismiss_lbl, "DISMISS");
    lv_obj_add_event_cb(s_dismiss, dismiss_cb, LV_EVENT_CLICKED, NULL);

    // The dock face carries the puck's colour too, dimmed: four in a row read as a set.
    s_dock_num = label(s_root, &kt_digits_168, C_TEXT);
    lv_obj_set_style_text_color(s_dock_num, lv_color_mix(lv_color_hex(s_accent), lv_color_black(), 153), 0);
    lv_label_set_text_fmt(s_dock_num, "%d", v->puck->id);
    lv_obj_align(s_dock_num, LV_ALIGN_TOP_MID, 0, 110);
    s_dock_batt = label(s_root, &kt_text_26, C_HINT);
    lv_obj_align(s_dock_batt, LV_ALIGN_TOP_MID, 0, 330);

    // Settings: one big row per setting; tap to toggle or cycle.
    s_set_info = label(s_root, &kt_text_22, C_HINT);
    lv_obj_align(s_set_info, LV_ALIGN_TOP_LEFT, 22, 56);
    for (int i = 0; i < APP_SET_COUNT; i++) {
        lv_obj_t *l;
        s_set_row[i] = button(s_root, 16, 88 + i * 58, W - 32, 50, &kt_text_26, &l);
        lv_obj_set_style_radius(s_set_row[i], 14, 0);
        style_filled(s_set_row[i], l, C_CHIP, C_TEXT);
        lv_label_set_text(l, app_setting_label((app_setting_t)i));
        lv_obj_align(l, LV_ALIGN_LEFT_MID, 14, 0);
        s_set_val[i] = label(s_set_row[i], &kt_text_26, s_accent);
        lv_obj_align(s_set_val[i], LV_ALIGN_RIGHT_MID, -14, 0);
        lv_obj_add_event_cb(s_set_row[i], setting_cb, LV_EVENT_CLICKED, (void *)(intptr_t)i);
    }
    lv_obj_t *dl;
    s_set_done = button(s_root, 16, 386, W - 32, 50, &kt_text_34, &dl);
    lv_obj_set_style_radius(s_set_done, 14, 0);
    style_filled(s_set_done, dl, s_accent, 0x000000);
    lv_label_set_text(dl, "DONE");
    lv_obj_add_event_cb(s_set_done, settings_done_cb, LV_EVENT_CLICKED, NULL);

    // Another puck's alarm: a pill in that puck's colour, in place of the header, so it
    // never covers this puck's time.
    s_banner = box(s_root);
    lv_obj_set_pos(s_banner, 16, 4);
    lv_obj_set_size(s_banner, W - 32, 44);
    lv_obj_set_style_radius(s_banner, 22, 0);
    lv_obj_set_style_bg_opa(s_banner, LV_OPA_COVER, 0);
    s_banner_lbl = label(s_banner, &kt_text_26, 0x000000);
    lv_obj_center(s_banner_lbl);

    s_shield = box(lv_layer_top());
    lv_obj_set_size(s_shield, W, H);
    lv_obj_set_clickable(s_shield, true);
    lv_obj_add_event_cb(s_shield, shield_cb, LV_EVENT_PRESSED, NULL);
    lv_obj_add_event_cb(s_shield, shield_cb, LV_EVENT_PRESSING, NULL);
}

// ---- per-mode layout --------------------------------------------------------------

static mode_t mode_for(const app_view_t *v)
{
    if (v->screen_off && v->state != KT_STATE_ALARMING) return M_OFF;
    if (v->settings_open) return M_SETTINGS;
    if (v->dock_face) return M_DOCK;
    switch (v->state) {
    case KT_STATE_RUNNING: return tick_before(lv_tick_get(), s_live_until) ? M_RUN_LIVE : M_RUN_LOCKED;
    case KT_STATE_PAUSED: return M_PAUSED;
    case KT_STATE_ALARMING: return M_ALARM;
    default: return M_READY;
    }
}

static void enter_mode(mode_t m)
{
    const bool ready = m == M_READY, run = m == M_RUN_LOCKED || m == M_RUN_LIVE, alarm = m == M_ALARM;
    const bool dock = m == M_DOCK, off = m == M_OFF, set = m == M_SETTINGS;

    lv_obj_set_style_bg_color(s_root, alarm ? lv_color_hex(s_accent) : lv_color_black(), 0);
    show(s_id, !dock && !off);
    lv_obj_set_style_text_color(s_id, alarm ? lv_color_black() : lv_color_hex(s_accent), 0);
    show(s_hdr, !dock && !off);
    show(s_tide, run || m == M_PAUSED);
    show(s_ghost_hi, ready);
    show(s_ghost_lo, ready);
    show(s_drum, ready);
    show(s_digits, !dock && !off && !set);
    show(s_set_info, set);
    for (int i = 0; i < APP_SET_COUNT; i++) show(s_set_row[i], set);
    show(s_set_done, set);
    show(s_chips, ready);
    show(s_start, ready);
    show(s_unlock_hint, m == M_RUN_LOCKED);
    show(s_unlock_bar, m == M_RUN_LOCKED);
    show(s_primary, m == M_PAUSED || m == M_RUN_LIVE);
    show(s_secondary, m == M_PAUSED);
    show(s_pair, alarm || m == M_RUN_LIVE);
    show(s_dismiss, alarm);
    show(s_dock_num, dock);
    show(s_dock_batt, dock);
    show(s_shield, m == M_RUN_LOCKED || dock || off);

    lv_obj_set_style_text_color(s_digits, alarm ? lv_color_black() : lv_color_hex(m == M_PAUSED ? C_DIM : C_TEXT), 0);
    lv_obj_align(s_ghost_hi, LV_ALIGN_TOP_MID, 0, 54);
    lv_obj_align(s_ghost_lo, LV_ALIGN_TOP_MID, 0, 238);
    s_digits_small = s_alarm_tight = s_hint_lit = -1;  // fonts and spacing are applied with the first text
    if (alarm) s_alarm_since = lv_tick_get();

    // "DONE" on the alarm is the one status word that has to carry: bold, a size up.
    lv_obj_set_style_text_font(s_hdr, alarm ? &kt_text_34 : &kt_text_26, 0);
    lv_obj_align(s_hdr, LV_ALIGN_TOP_RIGHT, -22, alarm ? 10 : 18);

    if (run || m == M_PAUSED) {
        lv_obj_set_style_bg_color(s_tide, m == M_PAUSED ? lv_color_white() : lv_color_hex(s_accent), 0);
        lv_obj_set_style_bg_opa(s_tide, m == M_PAUSED ? 18 : 51, 0);
        lv_obj_set_style_border_color(s_tide, lv_color_hex(s_accent), 0);
        lv_obj_set_style_border_opa(s_tide, m == M_PAUSED ? LV_OPA_TRANSP : 153, 0);
    }

    if (m == M_PAUSED) {
        style_filled(s_primary, s_primary_lbl, s_accent, 0x000000);
        lv_obj_set_pos(s_primary, 16, 284);
        lv_obj_set_height(s_primary, 76);
        lv_label_set_text(s_primary_lbl, "RESUME");
        style_outline(s_secondary, s_secondary_lbl, C_OUTLINE, C_DIM);
    } else if (m == M_RUN_LIVE) {
        style_filled(s_primary, s_primary_lbl, s_accent, 0x000000);
        lv_obj_set_pos(s_primary, 16, 284);
        lv_obj_set_height(s_primary, 68);
        lv_label_set_text(s_primary_lbl, "PAUSE");
        lv_obj_set_pos(s_pair, 16, 364);
        lv_obj_set_height(s_pair, 64);
        for (int i = 0; i < 2; i++) {
            lv_obj_set_height(s_pair_btn[i], 64);
            style_outline(s_pair_btn[i], s_pair_lbl[i], C_OUTLINE, C_TEXT);
        }
    } else if (alarm) {
        lv_obj_set_pos(s_pair, 16, 222);
        lv_obj_set_height(s_pair, 70);
        for (int i = 0; i < 2; i++) {
            lv_obj_set_height(s_pair_btn[i], 70);
            style_outline(s_pair_btn[i], s_pair_lbl[i], 0x000000, 0x000000);
        }
    }
    for (size_t i = 0; i < CACHE_SLOTS; i++) snprintf(s_cache[i], sizeof s_cache[i], "\x01");  // force fresh text
    s_hdr_color = s_banner_color = NO_COLOR;
    s_blink = -1;
}

// The time, in the size that fits. Hours of two digits ("12h30") and the alarm's count
// need the smaller face; from ten minutes over, the alarm also closes up its spacing.
// Styles are written only when the choice changes.
static void set_time(mode_t m, const char *text)
{
    const bool alarm = m == M_ALARM;
    const int small = alarm || (strchr(text, 'h') != NULL && strlen(text) >= 5);
    const int tight = alarm && strlen(text) >= strlen(MINUS) + 5;  // "-10:00" and longer
    if (small != s_digits_small) {
        s_digits_small = small;
        lv_obj_set_style_text_font(s_digits, small ? &kt_digits_150 : &kt_digits_168, 0);
        const int32_t y = alarm ? 56 : (m == M_PAUSED ? 70 : m == M_READY ? 104 : 96) + (small ? 12 : 0);
        lv_obj_align(s_digits, LV_ALIGN_TOP_MID, 0, y);
    }
    if (tight != s_alarm_tight) {
        s_alarm_tight = tight;
        lv_obj_set_style_text_letter_space(s_digits, tight ? -6 : alarm ? -3 : -2, 0);
    }
    set_text(s_digits, 0, text);
}

// ---- public -----------------------------------------------------------------------

void ui_create(const app_view_t *v)
{
    s_mode = M_NONE;
    s_live_until = lv_tick_get();
    build(v);
    ui_update(v);
}

void ui_update(const app_view_t *v)
{
    if (!s_root) return;

    const mode_t m = mode_for(v);
    if (m != s_mode) {
        enter_mode(m);
        s_mode = m;
    }
    lv_obj_set_pos(s_root, v->shift_x, v->shift_y);

    char buf[48], t[16];
    switch (m) {
    case M_READY: {
        const int32_t val = v->ready_s;
        kt_format_duration(val, buf, sizeof buf);
        set_time(m, buf);
        const int32_t lo = kt_dial_step(val, -1), hi = kt_dial_step(val, +1);
        // Smaller value above, larger below: swipe up to add time.
        if (lo > 0 && lo < val) kt_format_duration(lo, buf, sizeof buf);
        else buf[0] = 0;
        set_text(s_ghost_hi, 1, buf);
        if (hi > val) kt_format_duration(hi, buf, sizeof buf);
        else buf[0] = 0;
        set_text(s_ghost_lo, 2, buf);
        if (v->battery_empty) {
            snprintf(buf, sizeof buf, "EMPTY: PUT ON DOCK");
            hdr_color(C_WARN);
        } else if (v->low_battery) {
            snprintf(buf, sizeof buf, "LOW BATTERY");
            hdr_color(C_WARN);
        } else if (v->state == KT_STATE_DISMISSED) {
            snprintf(buf, sizeof buf, "DONE");
            hdr_color(s_accent);
        } else if (v->missed_valid) {
            // An alarm rang out with nobody there. Stays until the next start.
            kt_format_clock(v->missed_hour, v->missed_min, v->clock_24h, t, sizeof t);
            snprintf(buf, sizeof buf, "rang at %s", t);
            hdr_color(s_accent);
        } else {
            snprintf(buf, sizeof buf, "swipe to set");
            hdr_color(C_HINT);
        }
        set_text(s_hdr, 3, buf);
        break;
    }
    case M_RUN_LOCKED:
    case M_RUN_LIVE:
    case M_PAUSED: {
        kt_format_duration(v->display_s, buf, sizeof buf);
        set_time(m, buf);
        if (m == M_PAUSED && v->battery_empty) {
            snprintf(buf, sizeof buf, "EMPTY: PUT ON DOCK");
            hdr_color(C_WARN);
        } else if (m == M_PAUSED) {
            snprintf(buf, sizeof buf, "PAUSED");
            hdr_color(s_accent);
        } else if (v->low_battery) {
            snprintf(buf, sizeof buf, "LOW BATTERY");
            hdr_color(C_WARN);
        } else if (v->ready_valid) {
            kt_format_clock(v->ready_hour, v->ready_min, v->clock_24h, t, sizeof t);
            snprintf(buf, sizeof buf, "ready at %s", t);
            hdr_color(C_DIM);
        } else {
            buf[0] = 0;
        }
        set_text(s_hdr, 3, buf);
        const int32_t h = (1000 - v->progress_pm) * (H - HEADER_H) / 1000;
        lv_obj_set_height(s_tide, h);
        lv_obj_set_y(s_tide, H - h);
        if (m == M_RUN_LOCKED) {
            const int lit = tick_before(lv_tick_get(), s_hint_until);
            if (lit != s_hint_lit) {
                s_hint_lit = lit;
                lv_obj_set_style_text_color(s_unlock_hint, lv_color_hex(lit ? C_TEXT : C_DIM), 0);
                lv_obj_set_style_bg_color(s_unlock_bar, lv_color_hex(lit ? s_accent : C_HINT), 0);
            }
        }
        break;
    }
    case M_ALARM: {
        const int32_t o = v->overdue_s > 99 * 60 + 59 ? 99 * 60 + 59 : v->overdue_s;
        snprintf(buf, sizeof buf, MINUS "%d:%02d", (int)(o / 60), (int)(o % 60));
        set_time(m, buf);
        set_text(s_hdr, 3, "DONE");
        hdr_color(0x000000);
        // Gentle blink: full colour and a darker shade, twice a second.
        const int phase = (int)((lv_tick_get() / 500) % 2);
        if (phase != s_blink) {
            s_blink = phase;
            lv_obj_set_style_bg_color(s_root, phase ? lv_color_darken(lv_color_hex(s_accent), 60) : lv_color_hex(s_accent), 0);
        }
        break;
    }
    case M_DOCK: {
        if (v->missed_valid) {
            kt_format_clock(v->missed_hour, v->missed_min, v->clock_24h, t, sizeof t);
            snprintf(buf, sizeof buf, "rang at %s", t);
        } else if (v->power.charge_done) {
            snprintf(buf, sizeof buf, LV_SYMBOL_CHARGE " full");
        } else {
            snprintf(buf, sizeof buf, LV_SYMBOL_CHARGE " %d %%", v->power.battery_pct);
        }
        set_text(s_dock_batt, 4, buf);
        break;
    }
    case M_SETTINGS: {
        snprintf(buf, sizeof buf, "PUCK %d  -  %d%%  -  CLOCK %s", v->puck->id, v->power.battery_pct,
                 v->time_valid ? "OK" : "NOT SET");
        set_text(s_set_info, 4, buf);
        set_text(s_hdr, 3, "SETTINGS");
        hdr_color(s_accent);
        for (int i = 0; i < APP_SET_COUNT; i++) set_text(s_set_val[i], 6 + i, app_setting_value((app_setting_t)i));
        break;
    }
    default: break;
    }

    // Lit only to show the banner: the shield stays up so a stray touch can't start a timer.
    if (m == M_READY) {
        s_wake_only = v->wake_only;
        show(s_shield, s_wake_only);
    } else {
        s_wake_only = false;
    }

    const bool banner = v->peer_id && m != M_ALARM && m != M_SETTINGS && m != M_OFF;
    show(s_banner, banner);
    if (banner) {
        if (v->peer_accent != s_banner_color) {
            s_banner_color = v->peer_accent;
            lv_obj_set_style_bg_color(s_banner, lv_color_hex(v->peer_accent), 0);
        }
        snprintf(buf, sizeof buf, "PUCK %d IS DONE", v->peer_id);
        set_text(s_banner_lbl, 5, buf);
    }
}

void ui_destroy(void)
{
    if (s_shield) lv_obj_delete(s_shield);
    if (s_root) lv_obj_delete(s_root);
    s_shield = NULL;
    s_root = NULL;
}
