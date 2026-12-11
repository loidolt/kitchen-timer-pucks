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
#define REPEAT_GUARD_MS 350    // after closing a menu, absorb a second tap at the same place
#define REPEAT_RADIUS_PX 24    // allow for a fingertip landing slightly off centre on a repeat
#define HEADER_H 50            // puck number and status line; the tide stays below it
#define HOLD_CANCEL_MS 1000    // HOLD TO CANCEL: the fill takes this long to cross the button
#define HOLD_RETURN_MS 200     // let go early: the fill drains back in at most this long
#define HOLD_W (W - 32)        // the cancel button's width, which the fill grows to
#define TRANS_MS 300           // pause <-> run: the digits and the tide glide this long
#define TRANS_FADE_MS 220      // ...and the buttons that appear fade and rise in this long
#define TRANS_FADE_DELAY_MS 60 // ...starting a moment later, so the eye follows the time first
#define TRANS_RISE_PX 10
#define SWELL_MS 500           // alarm: half a swell, full colour to the darker shade (or back)
#define SWELL_DARKEN 60        // how much darker the deep end of the swell is
#define FLOOD_MS 700           // time's up: the tide's line rises and fills the screen this long
#define DOCK_NUM_Y 110         // the dock face's number, and its height (kt_digits_168)
#define DOCK_NUM_H 123
#define DOCK_FADE_MS 600       // ready <-> dock face: one fades down as the other fades up
#define BREATHE_MS 1500        // paused: the frozen tide line brightens (then dims) this long
#define BREATHE_LO 70          // ...between these strengths
#define BREATHE_HI 210
#define RECENTRE_MS 420        // the time gains or loses a character: it glides back to centre
#define START_MS 550           // START: the tide's line rises to its starting height this long
#define QUICK_IDLE_MS 10000    // QUICK SET untouched this long: back to the ready screen
#define QUICK_COUNT APP_QUICK_COUNT  // QUICK SET tiles, two columns (times: app_quick_min)
#define QUICK_TW ((W - 32 - 8) / 2)  // ...each this big
#define QUICK_TH 68
#define ROLL_MS 180            // a quick time chosen: the new time rolls in from above or below
#define ROLL_PX 18
#define DRUM_ROLL_MS 110       // a drum step: the new value eases from where the old one was
#define DRUM_REST_MS 220       // the drum, let go mid-step, glides back onto the value
#define PRESS_DIP_PX 3         // ...and in by this much all round, corners following
#define PRESS_MS 90            // buttons dip under the finger this fast
#define EXIT_MS 500            // leaving the alarm: the line drops away this long
#define EDGE_PX 3              // the leading line of a fill (alarm rise, HOLD TO CANCEL)
#define BLEED_PX APP_DOCK_SHIFT_PX  // carry edge-to-edge fills past the largest burn-in shift
#define PICK_MAX_MIN 120       // the add-time picker lists 1..this many minutes
#define PICK_DEFAULT_MIN 10    // where it opens the first time (then: the last amount added)
#define PICK_ROWS 5            // rows in view; the outer ones fade out
#define PICK_LINE_SPACE 14
#define PICK_IDLE_MS 10000     // untouched this long: the picker closes, nothing added
#define PICK_SNAP_MS 320       // the wheel's glide to rest after a flick or a tap on a row
#define SET_LIST_Y 86          // Settings: the scrolling list of rows, between the info line and DONE
#define SET_LIST_H 294         // five rows and a sliver of the sixth, so it reads as "more below"
#define SET_ROW_PITCH 56
#define SET_ROW_H 50

_Static_assert(PICK_MAX_MIN == APP_QUICK_MAX_MIN, "the tile editor reuses the add-time wheel");

// Four text levels and two surfaces. Each means one thing.
#define C_TEXT 0xFFFFFF     // the time, button labels
#define C_DIM 0xB0B0B0      // secondary: status line, paused time, quiet buttons
#define C_HINT 0x8A8A8A     // hints and small print
#define C_GHOST 0x6A6A6A    // the drum's neighbouring values
#define C_CHIP 0x1E1E1E     // filled surface
#define C_OUTLINE 0x4A4A4A  // outlined surface
#define C_WARN 0xFF6B6B

typedef enum {
    M_NONE = -1, M_READY, M_RUN_LOCKED, M_RUN_LIVE, M_PAUSED, M_ALARM, M_DOCK, M_OFF, M_SETTINGS, M_PICK, M_QUICK,
    M_QEDIT,  // Settings > QUICK SET TIMES: the tiles, a tap edits one
    M_QTILE,  // ...editing one: the minutes wheel, CANCEL / SAVE
    M_UPDATE, // Settings > FIRMWARE UPDATE: where to upload, the code, progress
} mode_t;

static lv_obj_t *s_root, *s_tide, *s_id, *s_hdr, *s_ghost_hi, *s_digits, *s_ghost_lo, *s_drum;
static lv_obj_t *s_quick_btn, *s_start, *s_unlock_hint, *s_unlock_bar;
// QUICK SET page: big tiles of common times. A tile sets the time and goes back to the ready
// screen (START or PWR then runs it), so a wrong tile never starts a timer.
static lv_obj_t *s_quick_tile[QUICK_COUNT], *s_quick_back;
static bool s_quick_open;
static int32_t s_quick_ready;     // the ready time while it is open
static int32_t s_quick_sel = -2;  // tile marked as matching that time (-1 none, -2 not drawn yet)
static int s_quick_roll;          // set on a tile tap: the ready screen rolls the new time in
static lv_obj_t *s_quick_num[QUICK_COUNT], *s_quick_unit[QUICK_COUNT];
static int s_quick_shown[QUICK_COUNT];  // minutes each tile shows now (0: not drawn yet)
// Editing the QUICK SET times, inside Settings (closes with them).
typedef enum { QE_OFF = 0, QE_GRID, QE_TILE } qedit_t;
static qedit_t s_qedit;
static int s_qedit_tile;          // QE_TILE: the tile being changed
static int s_qedit_mark = -1;     // QE_GRID: outline the tile just saved, where it sorted to
static lv_obj_t *s_qedit_btn[2], *s_qedit_lbl[2];  // RESET, DONE
static lv_obj_t *s_primary, *s_primary_lbl, *s_secondary, *s_secondary_lbl;
static lv_obj_t *s_pair, *s_pair_btn[3], *s_pair_lbl[3], *s_dismiss, *s_dismiss_lbl;
static lv_obj_t *s_dock_num, *s_dock_batt, *s_dock_tide, *s_shield;
static int32_t s_dock_level = H;  // dock face: y of the charge line (H: none)
static lv_obj_t *s_set_info, *s_set_list, *s_set_row[APP_SET_COUNT], *s_set_val[APP_SET_COUNT], *s_set_done;
static lv_obj_t *s_banner, *s_banner_lbl;
// FIRMWARE UPDATE page: the address to open, the code the page asks for, progress, BACK.
static lv_obj_t *s_upd_hint, *s_upd_addr, *s_upd_cap, *s_upd_code, *s_upd_bar, *s_upd_fill, *s_upd_msg, *s_upd_ver;
static lv_obj_t *s_upd_back;
static uint32_t s_upd_msg_color = 0xFFFFFFFFu;  // NO_COLOR: not written yet
static int32_t s_upd_fill_w = -1;
static lv_obj_t *s_pause_line, *s_resume_hint;  // paused: the frozen tide line, "resume now, ready at"
static int32_t s_hold_w;  // how far the fill has crossed the button, 0..HOLD_W
// Pause <-> run transition. Each value is where its animation is now, so a quick PWR
// pause-resume reverses from mid-way instead of jumping.
static int32_t s_digit_mix;          // 0 = running white .. 255 = paused grey
static int32_t s_tide_mix;           // 0 = running tint .. 255 = paused tint
static int32_t s_digits_y = -1;      // y the digits are aligned to (-1: not yet)
static int32_t s_digits_ty;          // their slide offset from there
static int32_t s_digits_tx;          // sideways offset while re-centring
static int32_t s_digits_w = -1;      // width of the time as last shown (-1: new screen)
static int32_t s_primary_h;
static bool s_glide_digits;          // set by enter_mode, used by the next set_time
// Alarm entry: the tide's line comes back up from the bottom and fills the screen with the
// puck's colour. While it rises, the fill draws the digits itself (white above the line,
// black below), so the time turns over exactly where the line passes.
static lv_obj_t *s_flood;
static bool s_flooding;
static int32_t s_flood_p;            // 0..1000 through the rise
static int32_t s_flood_level;        // the line's y, px from the top
static int32_t s_exit_level;         // take over the line where an interrupted alarm rise left it
static lv_opa_t s_flood_opa;         // the fill's strength (the snooze thins it to the tide)
// RISE: the alarm arrives. DRAIN: dismissed, the line drops off the bottom. SINK: snoozed,
// the line drops to where the new run's tide begins and the colour thins into that tide.
typedef enum { FILL_RISE, FILL_DRAIN, FILL_SINK } fill_kind_t;
static fill_kind_t s_flood_kind;
// Ready screen.
static int32_t s_drum_off;          // the drum's follow-the-finger offset, px
static int32_t s_drum_roll;          // a drum step's roll-in, eased back to 0, px (added to s_drum_off)
static int s_roll_dir;               // a quick time is coming in: roll from +1 below / -1 above
static int32_t s_tide_h;             // the tide's height for the time left
static int32_t s_tide_rise = 1000;   // 0..1000: how far a just-started tide has risen to it
static void flood_draw_cb(lv_event_t *e);
static void dock_num_cb(lv_event_t *e);
static void press_feedback(lv_obj_t *b, lv_color_t pressed_bg);
static void press_tint(lv_obj_t *b, lv_color_t tint, lv_opa_t opa);
static void drum_off_cb(void *o, int32_t v);
static void drum_roll_cb(void *o, int32_t v);
static void glide_ex(void *var, lv_anim_exec_xcb_t cb, int32_t from, int32_t to, uint32_t ms, uint32_t delay,
                     lv_anim_path_cb_t path, lv_anim_completed_cb_t done);
// Add-time picker ("MORE" next to +1 / +5): a wheel of minutes over the running or alarm screen.
static lv_obj_t *s_pick_band, *s_roller, *s_pick_unit, *s_pick_fade[2], *s_pick_note;
static lv_obj_t *s_pick_btn[2], *s_pick_lbl[2];
static bool s_pick_open;
static kt_state_t s_pick_state;   // what it was opened over; any change closes it
static uint32_t s_pick_touch;     // lv tick of the last touch on it
static int32_t s_pick_last = PICK_DEFAULT_MIN;
static int32_t s_pick_centre;     // row under the band as drawn (-1: not read yet)
static int32_t pick_centre_row(void);
static void quick_label(int i);

static mode_t s_mode = M_NONE;
static uint32_t s_accent;
static uint32_t s_live_until;  // lv tick ms; running touch is live until then
static uint32_t s_run_id;      // an unlock belongs to this run, even if two keys arrive together
static int32_t s_drum_last_y, s_drum_travel;  // travel in px x4 (gain)
static uint32_t s_drum_last_ms;
static int32_t s_shield_y0;
static bool s_shield_tracking;
static char s_cache[6 + APP_SET_COUNT + 5][48];
#define UPD_SLOT (6 + APP_SET_COUNT)  // the update page's five texts
#define CACHE_SLOTS (sizeof s_cache / sizeof s_cache[0])
// Last colours written by ui_update(). LVGL repaints an object on every style write, even
// when the value is unchanged, so anything set per tick goes through these.
#define NO_COLOR 0xFFFFFFFFu
static uint32_t s_hdr_color, s_banner_color;
static int s_blink;  // alarm swell: -1 = not started yet
static int s_digits_small, s_alarm_tight, s_hint_lit;  // -1 = not applied yet
static uint32_t s_alarm_since, s_hint_until;
static uint32_t s_repeat_until;
static lv_point_t s_repeat_point;
static bool s_wake_only;  // ready screen lit only for another puck's banner: touch just wakes

// ---- small helpers ----------------------------------------------------------------

static bool tick_before(uint32_t a, uint32_t b) { return (int32_t)(a - b) < 0; }

static bool area_and(lv_area_t *out, const lv_area_t *a, const lv_area_t *b)  // false: no overlap
{
    out->x1 = LV_MAX(a->x1, b->x1);
    out->y1 = LV_MAX(a->y1, b->y1);
    out->x2 = LV_MIN(a->x2, b->x2);
    out->y2 = LV_MIN(a->y2, b->y2);
    return out->x1 <= out->x2 && out->y1 <= out->y2;
}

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

static void guard_repeat(void)
{
    lv_indev_get_point(lv_indev_active(), &s_repeat_point);
    s_repeat_until = lv_tick_get() + REPEAT_GUARD_MS;
}

#ifdef KT_TOUCH_DEBUG
// Touch-debug builds (firmware: idf.py -DKT_TOUCH_DEBUG=1): every button's outcome, with
// the point and its label, so a missed tap shows whether it never arrived, landed beside
// the button, slid off (PRESS_LOST) or was absorbed by a guard.
#include <stdio.h>
static void touch_debug_cb(lv_event_t *e)
{
    const lv_event_code_t code = lv_event_get_code(e);
    const char *what = code == LV_EVENT_PRESSED ? "pressed" : code == LV_EVENT_CLICKED ? "CLICKED"
                     : code == LV_EVENT_PRESS_LOST ? "press LOST" : code == LV_EVENT_RELEASED ? "released" : NULL;
    if (!what) return;
    lv_obj_t *b = lv_event_get_current_target(e);
    lv_obj_t *l = lv_obj_get_child(b, 0);
    lv_point_t p = {0, 0};
    if (lv_indev_active()) lv_indev_get_point(lv_indev_active(), &p);
    lv_area_t a;
    lv_obj_get_coords(b, &a);
    printf("ui: button '%s' %s at %d,%d (button %d,%d..%d,%d)\n", l ? lv_label_get_text(l) : "?", what, (int)p.x,
           (int)p.y, (int)a.x1, (int)a.y1, (int)a.x2, (int)a.y2);
}
#endif

static void button_press_cb(lv_event_t *e)
{
    lv_indev_t *in = lv_indev_active();
    lv_point_t p;
    lv_indev_get_point(in, &p);
    if ((s_mode == M_ALARM && lv_tick_get() - s_alarm_since < ALARM_GUARD_MS) ||
        (tick_before(lv_tick_get(), s_repeat_until) &&
         LV_ABS(p.x - s_repeat_point.x) <= REPEAT_RADIUS_PX && LV_ABS(p.y - s_repeat_point.y) <= REPEAT_RADIUS_PX)) {
        lv_indev_wait_release(in);  // a slow lift must not turn an ignored press into a click
        lv_event_stop_processing(e);
#ifdef KT_TOUCH_DEBUG
        printf("ui: press at %d,%d absorbed by a guard (alarm start or repeat)\n", (int)p.x, (int)p.y);
#endif
    }
}

static lv_obj_t *button(lv_obj_t *parent, int32_t x, int32_t y, int32_t w, int32_t h, const lv_font_t *font,
                        lv_obj_t **lbl_out)
{
    lv_obj_t *b = lv_button_create(parent);
    lv_obj_remove_style_all(b);
    // Sliding off a button lets go of it: it un-dips and does not fire. (A swipe that starts
    // on a button, like the unlock swipe, must never press it.)
    lv_obj_set_press_lock(b, false);
    lv_obj_add_event_cb(b, button_press_cb, LV_EVENT_PRESSED, NULL);
#ifdef KT_TOUCH_DEBUG
    lv_obj_add_event_cb(b, touch_debug_cb, LV_EVENT_ALL, NULL);
#endif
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
    const hal_note_t n = {1400, 10, KT_NOTE_SOFT};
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
        lv_anim_delete(s_drum, drum_off_cb);
        return;
    }
    if (code == LV_EVENT_RELEASED || code == LV_EVENT_PRESS_LOST) {
        s_drum_travel = 0;
        glide_ex(s_drum, drum_off_cb, s_drum_off, 0, DRUM_REST_MS, 0, lv_anim_path_ease_out, NULL);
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

    // A step is taken half-way to the next detent, so what is left over is within half a
    // step either way: that is how far the column has moved off its value (at half scale).
    const int32_t detent = DRUM_STEP_PX * 4;
    const int32_t steps = (s_drum_travel + (s_drum_travel >= 0 ? detent / 2 : -detent / 2)) / detent;
    s_drum_travel -= steps * detent;
    const int32_t was_at = s_drum_off + s_drum_roll;
    drum_off_cb(s_drum, -s_drum_travel / 8);
    if (steps == 0) return;
    // A step moves the follow offset by a whole detent (from one side of the value to the
    // other). The new value takes over exactly where the old one was drawn and eases from
    // there into its offset, so a step never shows as a jump. Offset only, no fade: flicks
    // step many times a second.
    glide_ex(s_drum, drum_roll_cb, was_at - s_drum_off, 0, DRUM_ROLL_MS, 0, lv_anim_path_ease_out, NULL);
    int32_t v = app_timer()->set_s;
    for (int32_t i = 0; i < (steps > 0 ? steps : -steps); i++) v = kt_dial_step(v, steps > 0 ? +1 : -1);
    if (v < 1) v = kt_dial_step(0, +1);
    click_tick();
    app_send(KT_EV_SET_DURATION, v);
}

static void quick_open_cb(lv_event_t *e)
{
    (void)e;
    s_quick_open = true;
    s_quick_sel = -2;
    app_wake();  // redraw now, on the page
    // The tiles appear under the finger that just lifted: a tap that registers twice must
    // not set a time. (After the redraw: a change of screen clears the guard.)
    guard_repeat();
}

static void quick_close(void)
{
    s_quick_open = false;
    s_quick_roll = 0;
}

static void qedit_tile_open(int i);

static void quick_tile_cb(lv_event_t *e)
{
    const int i = (int)(intptr_t)lv_event_get_user_data(e);
    if (s_mode == M_QEDIT) {
        qedit_tile_open(i);
        return;
    }
    const int32_t s = app_quick_min(i) * 60;
    ensure_setting();  // while the page is still open: the ready screen comes back with the new time
    const int32_t was = s_quick_ready;
    quick_close();
    // Larger times sit below on the drum: they roll up into place, smaller ones down.
    s_quick_roll = s > was ? +1 : s < was ? -1 : 0;
    app_send(KT_EV_SET_DURATION, s);
    guard_repeat();  // the QUICK SET button comes back under the bottom row
}

static void quick_back_cb(lv_event_t *e)
{
    (void)e;
    quick_close();
    app_wake();
    guard_repeat();  // START comes back under BACK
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

// HOLD TO CANCEL: while the finger stays down, the puck's colour fills the button from the
// left behind a bright edge, turning the words black as it goes; when it reaches the
// right edge the timer is cancelled. Letting go (or sliding off)
// drains it back. A second press picks up where the fill is, so the time to cancel is
// always what is left of HOLD_CANCEL_MS.
static void hold_width_cb(void *o, int32_t v)
{
    s_hold_w = v;
    lv_obj_invalidate(o);
}

// The fill is drawn by the button itself, as the button's own shape cut off where the fill
// has reached: its corners are exactly the outline's, also while the button is dipped under
// the finger. It reaches out under the outline (drawn over it), so no seam shows between.
static bool hold_shape(lv_obj_t *b, lv_area_t *outer, int32_t *radius, int32_t *fill_x2)
{
    if (s_hold_w <= 0) return false;
    lv_area_t a;
    lv_obj_get_coords(b, &a);
    const int32_t tw = lv_obj_get_style_transform_width(b, LV_PART_MAIN);
    const int32_t th = lv_obj_get_style_transform_height(b, LV_PART_MAIN);
    const int32_t bw = lv_obj_get_style_border_width(b, LV_PART_MAIN);
    *outer = (lv_area_t){a.x1 - tw, a.y1 - th, a.x2 + tw, a.y2 + th};
    *radius = lv_obj_get_style_radius(b, LV_PART_MAIN);
    const int32_t x1 = outer->x1 + bw, w = outer->x2 - bw - x1 + 1;  // it crosses the inside
    *fill_x2 = x1 - 1 + w * s_hold_w / HOLD_W;
    if (s_hold_w >= HOLD_W) *fill_x2 = outer->x2;
    return *fill_x2 >= x1;
}

static void hold_draw_cb(lv_event_t *e)
{
    lv_obj_t *b = lv_event_get_current_target(e);
    lv_layer_t *layer = lv_event_get_layer(e);
    lv_area_t outer;
    int32_t radius, x2;
    if (!hold_shape(b, &outer, &radius, &x2)) return;
    const lv_area_t clip_ori = layer->_clip_area;
    const lv_area_t filled = {outer.x1, outer.y1, x2, outer.y2};
    lv_area_t c;
    if (lv_event_get_code(e) == LV_EVENT_DRAW_MAIN_END) {  // over the background, under the words
        lv_draw_rect_dsc_t d;
        lv_draw_rect_dsc_init(&d);
        d.radius = radius;
        d.bg_opa = LV_OPA_COVER;
        d.bg_color = lv_color_hex(s_accent);
        if (area_and(&c, &clip_ori, &filled)) {
            layer->_clip_area = c;
            lv_draw_rect(layer, &d, &outer);
        }
        // The leading edge: a lighter band, cut from the same shape so it bends at the ends.
        const lv_area_t edge = {x2 - EDGE_PX + 1, outer.y1, x2, outer.y2};
        if (area_and(&c, &clip_ori, &edge) && area_and(&c, &c, &filled)) {
            d.bg_color = lv_color_lighten(lv_color_hex(s_accent), 150);
            layer->_clip_area = c;
            lv_draw_rect(layer, &d, &outer);
        }
    } else {  // after the words: black over the filled part of them
        lv_area_t la;
        lv_obj_get_coords(s_secondary_lbl, &la);
        if (area_and(&c, &clip_ori, &filled)) {
            lv_draw_label_dsc_t ld;
            lv_draw_label_dsc_init(&ld);
            ld.text = lv_label_get_text(s_secondary_lbl);
            ld.font = lv_obj_get_style_text_font(s_secondary_lbl, LV_PART_MAIN);
            ld.color = lv_color_black();
            layer->_clip_area = c;
            lv_draw_label(layer, &ld, &la);
        }
    }
    layer->_clip_area = clip_ori;
}

static void hold_done_cb(lv_anim_t *a)
{
    (void)a;
    app_send(KT_EV_CANCEL, 0);
}

static void hold_anim(int32_t to, uint32_t full_ms, lv_anim_completed_cb_t done)
{
    lv_anim_delete(s_secondary, hold_width_cb);
    const int32_t dist = to > s_hold_w ? to - s_hold_w : s_hold_w - to;
    lv_anim_t a;
    lv_anim_init(&a);
    lv_anim_set_var(&a, s_secondary);
    lv_anim_set_exec_cb(&a, hold_width_cb);
    lv_anim_set_values(&a, s_hold_w, to);
    lv_anim_set_duration(&a, full_ms * (uint32_t)dist / HOLD_W);
    lv_anim_set_path_cb(&a, lv_anim_path_linear);  // steady, so it reads as a countdown
    if (done) lv_anim_set_completed_cb(&a, done);
    lv_anim_start(&a);
}

static void hold_style(bool held)
{
    lv_obj_set_style_border_color(s_secondary, lv_color_hex(held ? s_accent : C_OUTLINE), 0);
    lv_obj_set_style_text_color(s_secondary_lbl, lv_color_hex(held ? C_TEXT : C_DIM), 0);
}

static void hold_reset(void)
{
    lv_anim_delete(s_secondary, hold_width_cb);
    hold_width_cb(s_secondary, 0);
}

static void cancel_cb(lv_event_t *e)
{
    if (s_mode != M_PAUSED) return;
    if (lv_event_get_code(e) == LV_EVENT_PRESSED) {
        hold_style(true);
        hold_anim(HOLD_W, HOLD_CANCEL_MS, hold_done_cb);
    } else {  // released or slid off before the fill got across
        hold_style(false);
        hold_anim(0, HOLD_RETURN_MS, NULL);
    }
}

static void pair_cb(lv_event_t *e)
{
    if (s_mode == M_RUN_LIVE) keep_live();
    app_send(KT_EV_ADD_TIME, (int32_t)(intptr_t)lv_event_get_user_data(e));
}

static void dismiss_cb(lv_event_t *e)
{
    (void)e;
    app_send(KT_EV_DISMISS, 0);
}

static void setting_cb(lv_event_t *e)
{
    const app_setting_t which = (app_setting_t)(intptr_t)lv_event_get_user_data(e);
    if (which == APP_SET_UPDATE) {
        app_update_open();
        guard_repeat();  // BACK sits where DONE was
        return;
    }
    if (which != APP_SET_QUICK) {
        app_settings_cycle(which);
        return;
    }
    s_qedit = QE_GRID;
    s_qedit_mark = -1;
    app_wake();
    guard_repeat();  // tiles appear under the finger
}

static void set_list_scroll_cb(lv_event_t *e)
{
    (void)e;
    app_touch();  // reading down the list keeps Settings open
}

// ---- QUICK SET editor ----

static void qedit_tile_open(int i)
{
    s_qedit = QE_TILE;
    s_qedit_tile = i;
    s_pick_centre = -1;
    lv_roller_set_selected(s_roller, (uint32_t)(app_quick_min(i) - 1), LV_ANIM_OFF);
    app_wake();
    guard_repeat();  // CANCEL / SAVE sit where the bottom row of tiles was
}

static void qedit_btn_cb(lv_event_t *e)
{
    const bool done = (intptr_t)lv_event_get_user_data(e) != 0;
    if (done) {
        s_qedit = QE_OFF;  // back to the Settings list
        app_wake();
    } else {
        s_qedit_mark = -1;
        app_quick_reset();
    }
    guard_repeat();
}

static void update_back_cb(lv_event_t *e)
{
    (void)e;
    app_update_close();  // refused while an upload is written; BACK is hidden then anyway
    guard_repeat();
}

static void settings_done_cb(lv_event_t *e)
{
    (void)e;
    app_settings_close();
    guard_repeat();
}

// ---- add-time picker ----

static bool pick_alarm(void) { return s_pick_state == KT_STATE_ALARMING; }

static void pick_touched(void)
{
    s_pick_touch = lv_tick_get();
    app_picker_touch();  // keeps the screen awake; over the alarm, keeps it quiet
}

static void pick_open(void)
{
    s_pick_open = true;
    s_pick_state = app_timer()->state;
    s_pick_centre = -1;
    lv_roller_set_selected(s_roller, (uint32_t)(s_pick_last - 1), LV_ANIM_OFF);
    pick_touched();
    app_wake();  // redraw now, in the picker
}

static void pick_close(void)
{
    if (!s_pick_open) return;
    s_pick_open = false;
    if (!pick_alarm()) keep_live();  // return to the live controls of the same run
    app_picker_done();  // a hushed alarm rings again
}

static void more_cb(lv_event_t *e)
{
    (void)e;
    pick_open();
}

static void roller_cb(lv_event_t *e)
{
    (void)e;
    pick_touched();
}

static void pick_btn_cb(lv_event_t *e)
{
    const bool add = (intptr_t)lv_event_get_user_data(e) != 0;
    if (lv_event_get_code(e) == LV_EVENT_PRESSED) {
        pick_touched();
        // Stop on the visible row before a coasting wheel reaches its destination.
        if (add) lv_roller_set_selected(s_roller, (uint32_t)pick_centre_row(), LV_ANIM_OFF);
        return;
    }
    if (s_mode == M_QTILE) {  // the same wheel and buttons edit a QUICK SET tile: CANCEL / SAVE
        s_qedit = QE_GRID;
        s_qedit_mark = -1;
        if (add) s_qedit_mark = app_quick_set(s_qedit_tile, (int)lv_roller_get_selected(s_roller) + 1);
        app_wake();
        guard_repeat();
        return;
    }
    if (!add) {
        pick_close();
        app_wake();
        guard_repeat();
        return;
    }
    s_pick_last = (int32_t)lv_roller_get_selected(s_roller) + 1;
    s_pick_open = false;
    if (!pick_alarm()) keep_live();
    app_send(KT_EV_ADD_TIME, s_pick_last * 60);  // over the alarm: a snooze of that long
    app_picker_done();
    guard_repeat();
}

// The row under the band right now, also mid-flick (the roller itself only reports where
// it comes to rest).
static int32_t pick_centre_row(void)
{
    const lv_obj_t *lbl = lv_obj_get_child(s_roller, 0);
    const int32_t fh = lv_font_get_line_height(&kt_digits_56), row = fh + PICK_LINE_SPACE;
    const int32_t mid = lv_obj_get_content_height(s_roller) / 2 - fh / 2;
    int32_t i = (mid - lv_obj_get_y(lbl) + row / 2) / row;
    if (i < 0) i = 0;
    if (i > PICK_MAX_MIN - 1) i = PICK_MAX_MIN - 1;
    return i;
}

// The shield sits on the top layer and eats touches: on a dark/dock screen a touch only
// wakes it; on a locked running screen only a swipe up from the bottom unlocks.
static void shield_cb(lv_event_t *e)
{
    const lv_event_code_t code = lv_event_get_code(e);
    lv_point_t p;
    lv_indev_get_point(lv_indev_active(), &p);
    if (s_mode == M_DOCK || s_mode == M_OFF || s_wake_only) {
#ifdef KT_TOUCH_DEBUG
        if (code == LV_EVENT_PRESSED) printf("ui: shield (wake only) took press at %d,%d\n", (int)p.x, (int)p.y);
#endif
        if (code == LV_EVENT_PRESSED) app_wake();
        return;
    }
    if (code == LV_EVENT_PRESSED) {
#ifdef KT_TOUCH_DEBUG
        printf("ui: shield (locked screen) took press at %d,%d\n", (int)p.x, (int)p.y);
#endif
        s_hint_until = lv_tick_get() + HINT_LIT_MS;  // "I felt that: this is how"
        s_shield_y0 = p.y;
        s_shield_tracking = p.y >= UNLOCK_ZONE_Y;
        app_wake();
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
    // The content still measures W by H. The padded margin lets the tide cover the glass
    // when the number and the line drift together for burn-in protection.
    lv_obj_set_size(s_root, W + 2 * BLEED_PX, H + 2 * BLEED_PX);
    lv_obj_set_style_pad_all(s_root, BLEED_PX, 0);
    lv_obj_set_style_bg_opa(s_root, LV_OPA_COVER, 0);
    lv_obj_set_style_bg_color(s_root, lv_color_black(), 0);

    s_tide = box(s_root);
    lv_obj_set_x(s_tide, -BLEED_PX);
    lv_obj_set_width(s_tide, W + 2 * BLEED_PX);
    lv_obj_set_style_bg_opa(s_tide, LV_OPA_COVER, 0);
    lv_obj_set_style_border_side(s_tide, LV_BORDER_SIDE_TOP, 0);
    lv_obj_set_style_border_width(s_tide, 3, 0);

    // Paused: the tide's line stays where the time stopped, in grey, breathing. Its own thin
    // object, so breathing repaints 3 px, not the tide and the digits over it.
    s_pause_line = box(s_root);
    lv_obj_set_x(s_pause_line, -BLEED_PX);
    lv_obj_set_size(s_pause_line, W + 2 * BLEED_PX, EDGE_PX);
    lv_obj_set_style_bg_opa(s_pause_line, BREATHE_LO, 0);
    lv_obj_set_style_bg_color(s_pause_line, lv_color_hex(C_DIM), 0);
    lv_obj_set_clickable(s_pause_line, false);
    show(s_pause_line, false);

    s_flood = box(s_root);  // drawn by flood_draw_cb, under everything but the tide
    lv_obj_set_size(s_flood, W, H);
    lv_obj_set_clickable(s_flood, false);
    lv_obj_add_event_cb(s_flood, flood_draw_cb, LV_EVENT_DRAW_MAIN, NULL);
    show(s_flood, false);

    s_id = label(s_root, &kt_text_34, s_accent);
    lv_obj_set_pos(s_id, 22, 10);
    lv_label_set_text_fmt(s_id, "%d", v->puck->id);

    s_hdr = label(s_root, &kt_text_26, C_DIM);
    lv_obj_align(s_hdr, LV_ALIGN_TOP_RIGHT, -22, 18);

    s_ghost_hi = label(s_root, &kt_digits_56, C_GHOST);
    s_digits = label(s_root, &kt_digits_168, C_TEXT);
    lv_obj_set_style_text_letter_space(s_digits, -2, 0);
    s_ghost_lo = label(s_root, &kt_digits_56, C_GHOST);
    s_resume_hint = label(s_root, &kt_text_22, C_HINT);  // under the paused time
    lv_obj_set_width(s_resume_hint, W);
    lv_obj_set_style_text_align(s_resume_hint, LV_TEXT_ALIGN_CENTER, 0);
    lv_obj_set_pos(s_resume_hint, 0, 70 + 123 + 22);

    s_drum = box(s_root);  // invisible drag zone over the ready-screen digits
    lv_obj_set_pos(s_drum, 0, HEADER_H);
    lv_obj_set_size(s_drum, W, 236);
    lv_obj_set_clickable(s_drum, true);
    lv_obj_add_event_cb(s_drum, drum_cb, LV_EVENT_PRESSED, NULL);
    lv_obj_add_event_cb(s_drum, drum_cb, LV_EVENT_PRESSING, NULL);
    lv_obj_add_event_cb(s_drum, drum_cb, LV_EVENT_RELEASED, NULL);
    lv_obj_add_event_cb(s_drum, drum_cb, LV_EVENT_PRESS_LOST, NULL);

    // QUICK SET: opens the page of big preset tiles. Outlined, so START stays the one
    // coloured button.
    lv_obj_t *ql;
    s_quick_btn = button(s_root, 16, 292, W - 32, 58, &kt_text_34, &ql);
    lv_obj_set_style_radius(s_quick_btn, 14, 0);
    style_outline(s_quick_btn, ql, C_OUTLINE, C_TEXT);
    press_tint(s_quick_btn, lv_color_white(), 40);
    lv_label_set_text(ql, "QUICK SET");
    lv_obj_add_event_cb(s_quick_btn, quick_open_cb, LV_EVENT_CLICKED, NULL);

    // The page: two columns of minutes, the number big with "MIN" after it on its baseline.
    {
        const int32_t tw = QUICK_TW, th = QUICK_TH, gap = 8;  // quick_label() places the words
        for (int i = 0; i < QUICK_COUNT; i++) {
            lv_obj_t *l;
            lv_obj_t *b = s_quick_tile[i] = button(s_root, 16 + (i % 2) * (tw + gap), HEADER_H + 8 + (i / 2) * (th + gap),
                                                   tw, th, &kt_digits_56, &l);
            lv_obj_set_style_radius(b, 14, 0);
            style_filled(b, l, C_CHIP, C_TEXT);
            lv_obj_set_style_border_color(b, lv_color_hex(s_accent), 0);  // shown on the tile matching the time
            press_feedback(b, lv_color_hex(0x343434));  // lit a little under the finger
            lv_obj_set_align(l, LV_ALIGN_TOP_LEFT);
            s_quick_num[i] = l;
            s_quick_unit[i] = label(b, &kt_text_26, C_DIM);
            lv_label_set_text(s_quick_unit[i], "MIN");
            s_quick_shown[i] = 0;
            quick_label(i);
            lv_obj_add_event_cb(b, quick_tile_cb, LV_EVENT_CLICKED, (void *)(intptr_t)i);
        }
        lv_obj_t *bl;
        s_quick_back = button(s_root, 16, 364, W - 32, 70, &kt_text_34, &bl);
        style_outline(s_quick_back, bl, C_OUTLINE, C_TEXT);
        press_tint(s_quick_back, lv_color_white(), 40);
        lv_label_set_text(bl, "BACK");
        lv_obj_add_event_cb(s_quick_back, quick_back_cb, LV_EVENT_CLICKED, NULL);

        // Editing them (from Settings): the same tiles, RESET and DONE below.
        const int32_t bw = (W - 32) / 2 - 5;
        for (int i = 0; i < 2; i++) {
            s_qedit_btn[i] = button(s_root, 16 + i * (bw + 10), 364, bw, 70, &kt_text_34, &s_qedit_lbl[i]);
            lv_obj_set_style_radius(s_qedit_btn[i], 14, 0);
            if (i == 0) {
                style_outline(s_qedit_btn[i], s_qedit_lbl[i], C_OUTLINE, C_TEXT);
                press_tint(s_qedit_btn[i], lv_color_white(), 40);
            } else {
                style_filled(s_qedit_btn[i], s_qedit_lbl[i], s_accent, 0x000000);
                press_feedback(s_qedit_btn[i], lv_color_darken(lv_color_hex(s_accent), 50));
            }
            lv_label_set_text(s_qedit_lbl[i], i == 0 ? "RESET" : "DONE");
            lv_obj_add_event_cb(s_qedit_btn[i], qedit_btn_cb, LV_EVENT_CLICKED, (void *)(intptr_t)i);
        }
    }

    lv_obj_t *sl;
    s_start = button(s_root, 16, 360, W - 32, 78, &kt_text_34, &sl);
    lv_obj_set_style_radius(s_start, 18, 0);
    lv_obj_set_press_lock(s_start, false);
    style_filled(s_start, sl, s_accent, 0x000000);
    lv_label_set_text(sl, "START");
    lv_obj_add_event_cb(s_start, start_cb, LV_EVENT_CLICKED, NULL);
    press_feedback(s_start, lv_color_darken(lv_color_hex(s_accent), 50));

    s_unlock_hint = label(s_root, &kt_text_22, C_DIM);
    lv_label_set_text(s_unlock_hint, "swipe up to unlock");
    lv_obj_align(s_unlock_hint, LV_ALIGN_TOP_MID, 0, 380);
    s_unlock_bar = box(s_root);
    lv_obj_set_size(s_unlock_bar, 64, 6);
    lv_obj_set_pos(s_unlock_bar, (W - 64) / 2, 416);
    lv_obj_set_style_radius(s_unlock_bar, 3, 0);
    lv_obj_set_style_bg_opa(s_unlock_bar, LV_OPA_COVER, 0);

    s_primary = button(s_root, 16, 284, W - 32, 76, &kt_text_34, &s_primary_lbl);
    press_feedback(s_primary, lv_color_darken(lv_color_hex(s_accent), 50));
    lv_obj_add_event_cb(s_primary, primary_cb, LV_EVENT_CLICKED, NULL);
    s_secondary = button(s_root, 16, 372, W - 32, 60, &kt_text_34, &s_secondary_lbl);
    press_tint(s_secondary, lv_color_white(), 24);  // its fill does the rest
    lv_label_set_text(s_secondary_lbl, "HOLD TO CANCEL");
    lv_obj_set_press_lock(s_secondary, false);  // sliding off counts as letting go
    lv_obj_set_style_border_post(s_secondary, true, 0);  // the outline stays on top of the fill
    // The fill (hold_draw_cb): the puck's colour behind a lighter leading edge, turning the
    // words black exactly where it has reached.
    lv_obj_add_event_cb(s_secondary, hold_draw_cb, LV_EVENT_DRAW_MAIN_END, NULL);
    lv_obj_add_event_cb(s_secondary, hold_draw_cb, LV_EVENT_DRAW_POST, NULL);
    lv_obj_add_event_cb(s_secondary, cancel_cb, LV_EVENT_PRESSED, NULL);
    lv_obj_add_event_cb(s_secondary, cancel_cb, LV_EVENT_RELEASED, NULL);
    lv_obj_add_event_cb(s_secondary, cancel_cb, LV_EVENT_PRESS_LOST, NULL);

    // +1 MIN, +5 MIN, and MORE, which opens the picker for any other amount.
    s_pair = box(s_root);
    lv_obj_set_size(s_pair, W - 32, 70);
    const int32_t pw = (W - 32 - 2 * 8) / 3;
    static const char *pair_names[3] = {"+1 MIN", "+5 MIN", "MORE"};
    for (int i = 0; i < 3; i++) {
        s_pair_btn[i] = button(s_pair, i * (pw + 8), 0, pw, 70, &kt_text_34, &s_pair_lbl[i]);
        press_tint(s_pair_btn[i], lv_color_white(), 40);  // over the alarm: see enter_mode
        lv_label_set_text(s_pair_lbl[i], pair_names[i]);
        // The unlock swipe starts on this row: a swipe that slides off must not fire it.
        lv_obj_set_press_lock(s_pair_btn[i], false);
        if (i < 2) lv_obj_add_event_cb(s_pair_btn[i], pair_cb, LV_EVENT_CLICKED, (void *)(intptr_t)(i == 0 ? 60 : 300));
        else lv_obj_add_event_cb(s_pair_btn[i], more_cb, LV_EVENT_CLICKED, NULL);
    }

    // The picker: a wheel of minutes. It follows the finger, coasts after a flick and
    // glides to rest on a row; rows fade out towards the edges. The band behind it marks
    // the amount that ADD will add.
    const int32_t fh = lv_font_get_line_height(&kt_digits_56);
    const int32_t roller_h = PICK_ROWS * (fh + PICK_LINE_SPACE);  // what set_visible_row_count gives
    const int32_t roller_y = HEADER_H + 2, band_h = fh + 22;
    s_pick_band = box(s_root);
    lv_obj_set_pos(s_pick_band, 16, roller_y + roller_h / 2 - band_h / 2);
    lv_obj_set_size(s_pick_band, W - 32, band_h);
    lv_obj_set_style_radius(s_pick_band, 14, 0);
    lv_obj_set_style_bg_opa(s_pick_band, LV_OPA_COVER, 0);
    lv_obj_set_style_bg_color(s_pick_band, lv_color_hex(C_CHIP), 0);
    lv_obj_set_style_border_width(s_pick_band, 3, 0);
    lv_obj_set_style_border_color(s_pick_band, lv_color_hex(s_accent), 0);
    s_pick_unit = label(s_pick_band, &kt_text_34, C_DIM);
    lv_label_set_text(s_pick_unit, "MIN");
    // On the digits' baseline, as a unit reads after its number (positions are inside the border).
    lv_obj_set_pos(s_pick_unit, 193, band_h / 2 - 3 + fh / 2 + kt_text_34.base_line - lv_font_get_line_height(&kt_text_34));

    static char opts[PICK_MAX_MIN * 4];
    size_t n = 0;
    for (int i = 1; i <= PICK_MAX_MIN; i++) n += (size_t)snprintf(opts + n, sizeof opts - n, i > 1 ? "\n%d" : "%d", i);
    s_roller = lv_roller_create(s_root);
    lv_obj_remove_style_all(s_roller);
    lv_roller_set_options(s_roller, opts, LV_ROLLER_MODE_NORMAL);
    lv_obj_set_style_text_font(s_roller, &kt_digits_56, 0);
    lv_obj_set_style_text_font(s_roller, &kt_digits_56, LV_PART_SELECTED);
    lv_obj_set_style_text_color(s_roller, lv_color_hex(C_GHOST), 0);
    lv_obj_set_style_text_color(s_roller, lv_color_hex(C_TEXT), LV_PART_SELECTED);
    lv_obj_set_style_text_align(s_roller, LV_TEXT_ALIGN_RIGHT, 0);
    lv_obj_set_style_text_line_space(s_roller, PICK_LINE_SPACE, 0);
    lv_obj_set_style_anim_duration(s_roller, PICK_SNAP_MS, 0);
    lv_obj_set_pos(s_roller, 16, roller_y);
    // Full width, so a drag anywhere on the wheel turns it; the numbers end just left of "MIN".
    lv_obj_set_width(s_roller, W - 32);
    lv_obj_set_style_pad_right(s_roller, W - 32 - 182, 0);
    lv_roller_set_visible_row_count(s_roller, PICK_ROWS);
    lv_obj_add_event_cb(s_roller, roller_cb, LV_EVENT_PRESSED, NULL);
    lv_obj_add_event_cb(s_roller, roller_cb, LV_EVENT_PRESSING, NULL);
    lv_obj_add_event_cb(s_roller, roller_cb, LV_EVENT_VALUE_CHANGED, NULL);

    // Black-to-clear over the outer rows, so the wheel seems to turn away from view.
    for (int i = 0; i < 2; i++) {
        lv_obj_t *f = s_pick_fade[i] = box(s_root);
        const int32_t fade_h = (roller_h - band_h) / 2;
        lv_obj_set_size(f, W, fade_h);
        lv_obj_set_pos(f, 0, i == 0 ? roller_y : roller_y + roller_h - fade_h);
        lv_obj_set_style_bg_opa(f, LV_OPA_COVER, 0);
        lv_obj_set_style_bg_color(f, lv_color_black(), 0);
        lv_obj_set_style_bg_grad_color(f, lv_color_black(), 0);
        lv_obj_set_style_bg_grad_dir(f, LV_GRAD_DIR_VER, 0);
        lv_obj_set_style_bg_main_opa(f, i == 0 ? LV_OPA_COVER : 0, 0);
        lv_obj_set_style_bg_grad_opa(f, i == 0 ? 0 : LV_OPA_COVER, 0);
        lv_obj_set_clickable(f, false);  // touches go through to the wheel
    }

    s_pick_note = label(s_root, &kt_text_26, C_DIM);
    lv_obj_set_width(s_pick_note, W - 32);
    lv_obj_set_style_text_align(s_pick_note, LV_TEXT_ALIGN_CENTER, 0);
    lv_obj_set_pos(s_pick_note, 16, roller_y + roller_h + 6);

    const int32_t bw = (W - 32) / 2 - 5;
    for (int i = 0; i < 2; i++) {
        s_pick_btn[i] = button(s_root, 16 + i * (bw + 10), 364, bw, 70, &kt_text_34, &s_pick_lbl[i]);
        if (i == 0) style_outline(s_pick_btn[i], s_pick_lbl[i], C_OUTLINE, C_TEXT);
        else style_filled(s_pick_btn[i], s_pick_lbl[i], s_accent, 0x000000);
        if (i == 0) press_tint(s_pick_btn[i], lv_color_white(), 40);
        else press_feedback(s_pick_btn[i], lv_color_darken(lv_color_hex(s_accent), 50));
        lv_label_set_text(s_pick_lbl[i], i == 0 ? "CANCEL" : "ADD");
        lv_obj_set_press_lock(s_pick_btn[i], false);  // same row: a slide off does nothing
        lv_obj_add_event_cb(s_pick_btn[i], pick_btn_cb, LV_EVENT_PRESSED, (void *)(intptr_t)i);
        lv_obj_add_event_cb(s_pick_btn[i], pick_btn_cb, LV_EVENT_CLICKED, (void *)(intptr_t)i);
    }

    s_dismiss = button(s_root, 16, 306, W - 32, 126, &kt_text_34, &s_dismiss_lbl);
    lv_obj_set_style_radius(s_dismiss, 22, 0);
    press_feedback(s_dismiss, lv_color_hex(0x2A2A2A));  // after the radius: it follows it
    lv_obj_set_style_transform_scale(s_dismiss_lbl, 340, 0);  // ~45 px from the 34 px font
    lv_obj_set_style_transform_pivot_x(s_dismiss_lbl, lv_pct(50), 0);
    lv_obj_set_style_transform_pivot_y(s_dismiss_lbl, lv_pct(50), 0);
    style_filled(s_dismiss, s_dismiss_lbl, 0x000000, s_accent);
    lv_label_set_text(s_dismiss_lbl, "DISMISS");
    lv_obj_add_event_cb(s_dismiss, dismiss_cb, LV_EVENT_CLICKED, NULL);

    // The dock face carries the puck's colour too, dimmed: four in a row read as a set.
    // Behind it, a faint tide filled to the battery level, with the tide's thin line on top;
    // where the line has reached, the number is in full colour (dock_num_cb). Static: it
    // only repaints when the level moves.
    s_dock_tide = box(s_root);
    lv_obj_set_width(s_dock_tide, W + 2 * BLEED_PX);
    lv_obj_set_style_bg_opa(s_dock_tide, 60, 0);
    lv_obj_set_style_bg_color(s_dock_tide, lv_color_hex(s_accent), 0);
    lv_obj_set_style_border_side(s_dock_tide, LV_BORDER_SIDE_TOP, 0);
    lv_obj_set_style_border_width(s_dock_tide, EDGE_PX, 0);
    lv_obj_set_style_border_color(s_dock_tide, lv_color_hex(s_accent), 0);
    lv_obj_set_style_border_opa(s_dock_tide, 153, 0);
    lv_obj_set_clickable(s_dock_tide, false);
    s_dock_num = label(s_root, &kt_digits_168, C_TEXT);
    lv_obj_add_event_cb(s_dock_num, dock_num_cb, LV_EVENT_DRAW_POST, NULL);
    lv_obj_set_style_text_color(s_dock_num, lv_color_mix(lv_color_hex(s_accent), lv_color_black(), 153), 0);
    lv_label_set_text_fmt(s_dock_num, "%d", v->puck->id);
    lv_obj_align(s_dock_num, LV_ALIGN_TOP_MID, 0, DOCK_NUM_Y);
    s_dock_batt = label(s_root, &kt_text_26, C_HINT);
    lv_obj_align(s_dock_batt, LV_ALIGN_TOP_MID, 0, 330);

    // Settings: one big row per setting; tap to toggle or cycle.
    s_set_info = label(s_root, &kt_text_22, C_HINT);
    lv_obj_align(s_set_info, LV_ALIGN_TOP_LEFT, 22, 56);
    // The rows scroll under the info line; DONE stays put. A thin bar on the right says
    // where in the list you are.
    s_set_list = box(s_root);
    lv_obj_set_pos(s_set_list, 0, SET_LIST_Y);
    lv_obj_set_size(s_set_list, W, SET_LIST_H);
    lv_obj_set_scrollable(s_set_list, true);
    lv_obj_set_scroll_dir(s_set_list, LV_DIR_VER);
    lv_obj_set_scrollbar_mode(s_set_list, LV_SCROLLBAR_MODE_ON);
    lv_obj_set_style_width(s_set_list, 4, LV_PART_SCROLLBAR);
    lv_obj_set_style_radius(s_set_list, 2, LV_PART_SCROLLBAR);
    lv_obj_set_style_pad_right(s_set_list, 4, LV_PART_SCROLLBAR);
    lv_obj_set_style_bg_opa(s_set_list, LV_OPA_COVER, LV_PART_SCROLLBAR);
    lv_obj_set_style_bg_color(s_set_list, lv_color_hex(C_OUTLINE), LV_PART_SCROLLBAR);
    lv_obj_add_event_cb(s_set_list, set_list_scroll_cb, LV_EVENT_SCROLL, NULL);
    for (int i = 0; i < APP_SET_COUNT; i++) {
        lv_obj_t *l;
        s_set_row[i] = button(s_set_list, 16, i * SET_ROW_PITCH, W - 32, SET_ROW_H, &kt_text_26, &l);
        lv_obj_set_style_radius(s_set_row[i], 14, 0);
        press_feedback(s_set_row[i], lv_color_hex(0x343434));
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
    press_feedback(s_set_done, lv_color_darken(lv_color_hex(s_accent), 50));
    style_filled(s_set_done, dl, s_accent, 0x000000);
    lv_label_set_text(dl, "DONE");
    lv_obj_add_event_cb(s_set_done, settings_done_cb, LV_EVENT_CLICKED, NULL);

    // FIRMWARE UPDATE: left-aligned like the Settings info line.
    s_upd_hint = label(s_root, &kt_text_22, C_HINT);
    lv_obj_set_width(s_upd_hint, W - 44);
    lv_label_set_long_mode(s_upd_hint, LV_LABEL_LONG_WRAP);
    lv_obj_set_pos(s_upd_hint, 22, 58);
    s_upd_addr = label(s_root, &kt_text_34, C_TEXT);
    lv_obj_set_width(s_upd_addr, W - 44);
    lv_label_set_long_mode(s_upd_addr, LV_LABEL_LONG_DOT);
    lv_obj_set_pos(s_upd_addr, 22, 112);
    s_upd_cap = label(s_root, &kt_text_22, C_HINT);
    lv_obj_set_pos(s_upd_cap, 22, 172);
    lv_label_set_text(s_upd_cap, "CODE");
    s_upd_code = label(s_root, &kt_digits_56, s_accent);
    lv_obj_set_pos(s_upd_code, 22, 196);
    s_upd_bar = box(s_root);
    lv_obj_set_pos(s_upd_bar, 22, 276);
    lv_obj_set_size(s_upd_bar, W - 44, 10);
    lv_obj_set_style_radius(s_upd_bar, 5, 0);
    lv_obj_set_style_bg_opa(s_upd_bar, LV_OPA_COVER, 0);
    lv_obj_set_style_bg_color(s_upd_bar, lv_color_hex(C_CHIP), 0);
    s_upd_fill = box(s_upd_bar);
    lv_obj_set_size(s_upd_fill, 0, 10);
    lv_obj_set_style_radius(s_upd_fill, 5, 0);
    lv_obj_set_style_bg_opa(s_upd_fill, LV_OPA_COVER, 0);
    lv_obj_set_style_bg_color(s_upd_fill, lv_color_hex(s_accent), 0);
    s_upd_msg = label(s_root, &kt_text_26, C_TEXT);
    lv_obj_set_width(s_upd_msg, W - 44);
    lv_label_set_long_mode(s_upd_msg, LV_LABEL_LONG_WRAP);
    lv_obj_set_pos(s_upd_msg, 22, 296);
    s_upd_ver = label(s_root, &kt_text_22, C_HINT);
    lv_obj_set_width(s_upd_ver, W - 44);
    lv_label_set_long_mode(s_upd_ver, LV_LABEL_LONG_DOT);
    lv_obj_set_pos(s_upd_ver, 22, 350);
    lv_obj_t *ul;
    s_upd_back = button(s_root, 16, 386, W - 32, 50, &kt_text_34, &ul);
    lv_obj_set_style_radius(s_upd_back, 14, 0);
    press_feedback(s_upd_back, lv_color_hex(0x343434));
    style_outline(s_upd_back, ul, C_OUTLINE, C_TEXT);
    lv_label_set_text(ul, "BACK");
    lv_obj_add_event_cb(s_upd_back, update_back_cb, LV_EVENT_CLICKED, NULL);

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

// ---- pause <-> run transition -----------------------------------------------------
// The digits glide to their new place and colour, the tide changes tint, PAUSE becomes
// RESUME in place, and whatever buttons are new fade and rise in. All eased, all short:
// the state has already changed (and the cue sounded) when this starts.

static void glide_ex(void *var, lv_anim_exec_xcb_t cb, int32_t from, int32_t to, uint32_t ms, uint32_t delay,
                     lv_anim_path_cb_t path, lv_anim_completed_cb_t done)
{
    lv_anim_delete(var, cb);
    lv_anim_t a;
    lv_anim_init(&a);
    lv_anim_set_var(&a, var);
    lv_anim_set_exec_cb(&a, cb);
    lv_anim_set_values(&a, from, to);
    lv_anim_set_duration(&a, ms);
    lv_anim_set_delay(&a, delay);
    lv_anim_set_path_cb(&a, path);
    if (done) lv_anim_set_completed_cb(&a, done);
    cb(var, from);
    lv_anim_start(&a);
}

static void glide(void *var, lv_anim_exec_xcb_t cb, int32_t from, int32_t to, uint32_t ms, uint32_t delay)
{
    glide_ex(var, cb, from, to, ms, delay, lv_anim_path_ease_in_out, NULL);
}

static void digit_mix_cb(void *o, int32_t v)
{
    s_digit_mix = v;
    lv_obj_set_style_text_color(o, lv_color_mix(lv_color_hex(C_DIM), lv_color_hex(C_TEXT), (uint8_t)v), 0);
}

static void digits_ty_cb(void *o, int32_t v)
{
    s_digits_ty = v;
    lv_obj_set_style_translate_y(o, v, 0);
}

static void digits_tx_cb(void *o, int32_t v)
{
    s_digits_tx = v;
    lv_obj_set_style_translate_x(o, v, 0);
}

// Running: the puck's colour at 20 % with a 60 % top line. Paused: a faint grey, no line.
static void tide_cb(void *o, int32_t v)
{
    s_tide_mix = v;
    lv_obj_set_style_bg_color(o, lv_color_mix(lv_color_white(), lv_color_hex(s_accent), (uint8_t)v), 0);
    lv_obj_set_style_bg_opa(o, (lv_opa_t)(51 - (51 - 18) * v / 255), 0);
    lv_obj_set_style_border_opa(o, (lv_opa_t)(153 - 153 * v / 255), 0);
}

static void primary_h_cb(void *o, int32_t v)
{
    s_primary_h = v;
    lv_obj_set_height(o, v);
}

static void opa_cb(void *o, int32_t v) { lv_obj_set_style_opa(o, (lv_opa_t)v, 0); }
static void ty_cb(void *o, int32_t v) { lv_obj_set_style_translate_y(o, v, 0); }

static void settle(lv_obj_t *o)  // no fade in progress: fully there, in place
{
    lv_anim_delete(o, opa_cb);
    lv_anim_delete(o, ty_cb);
    lv_obj_set_style_opa(o, LV_OPA_COVER, 0);
    lv_obj_set_style_translate_y(o, 0, 0);
}

static void fade_out_done(lv_anim_t *a) { show((lv_obj_t *)a->var, false); }

// Something the new screen no longer has: shown a moment longer, fading, then gone.
static void fade_out_ms(lv_obj_t *o, uint32_t ms)
{
    show(o, true);
    glide_ex(o, opa_cb, LV_OPA_COVER, LV_OPA_TRANSP, ms, 0, lv_anim_path_ease_out, fade_out_done);
}

static void fade_out(lv_obj_t *o) { fade_out_ms(o, TRANS_FADE_MS * 3 / 4); }

static void fade_in_ms(lv_obj_t *o, uint32_t ms, uint32_t delay)
{
    glide(o, opa_cb, LV_OPA_TRANSP, LV_OPA_COVER, ms, delay);
    glide(o, ty_cb, TRANS_RISE_PX, 0, ms, delay);
}

static void fade_in_after(lv_obj_t *o, uint32_t delay) { fade_in_ms(o, TRANS_FADE_MS, delay); }

static void fade_in(lv_obj_t *o) { fade_in_after(o, TRANS_FADE_DELAY_MS); }

static bool is_run_mode(mode_t m) { return m == M_RUN_LOCKED || m == M_RUN_LIVE; }

// ---- alarm swell ------------------------------------------------------------------
// Once the rise has finished the colour breathes: eased from full to a darker shade and
// back, once a second. Same rhythm and depth as the old blink, without the hard edge.

static void swell_cb(void *o, int32_t v)
{
    lv_obj_set_style_bg_color(o, lv_color_darken(lv_color_hex(s_accent), (lv_opa_t)v), 0);
}

static void swell_start(void)
{
    lv_anim_t a;
    lv_anim_init(&a);
    lv_anim_set_var(&a, s_root);
    lv_anim_set_exec_cb(&a, swell_cb);
    lv_anim_set_values(&a, 0, SWELL_DARKEN);  // starts on the full colour the flood ends on
    lv_anim_set_duration(&a, SWELL_MS);
    lv_anim_set_reverse_duration(&a, SWELL_MS);
    lv_anim_set_repeat_count(&a, LV_ANIM_REPEAT_INFINITE);
    lv_anim_set_path_cb(&a, lv_anim_path_ease_in_out);
    lv_anim_start(&a);
}

static void swell_stop(void) { lv_anim_delete(s_root, swell_cb); }

// ---- alarm rise -------------------------------------------------------------------
// When the time runs out the tide, which has sunk to nothing, comes back: its line rises
// fast and slows as it nears the top, the puck's colour filling in behind it. The line
// itself is a lighter shade, so the edge reads as one crisp stroke, and it fades into the
// fill as it arrives. Everything it passes turns to the alarm's black.

static int32_t flood_ease(int32_t p)  // ease-out cubic, 0..1000
{
    const int32_t q = 1000 - p;
    return 1000 - q * q / 1000 * q / 1000;
}

static int32_t exit_ease(int32_t p)  // ease-in-out cubic, 0..1000: lets go, then lands softly
{
    if (p < 500) return 4 * p * p / 1000 * p / 1000;
    const int32_t q = 1000 - p;
    return 1000 - 4 * q * q / 1000 * q / 1000;
}

static void flood_draw_cb(lv_event_t *e)
{
    lv_layer_t *layer = lv_event_get_layer(e);
    lv_area_t a;
    lv_obj_get_coords(lv_event_get_current_target(e), &a);
    const int32_t p = s_flood_p, level = a.y1 + s_flood_level;
    const lv_color_t accent = lv_color_hex(s_accent);
    const bool rise = s_flood_kind == FILL_RISE;

    lv_draw_rect_dsc_t d;
    lv_draw_rect_dsc_init(&d);
    d.bg_opa = s_flood_opa;
    d.bg_color = accent;
    lv_area_t r = {a.x1, LV_MAX(level, a.y1), a.x2, a.y2};
    if (r.y1 <= r.y2) lv_draw_rect(layer, &d, &r);
    // The edge: full strength while it moves, blending into the fill over the last third
    // of a rise (it arrives at the top); on the way out it fades with the fill.
    const lv_opa_t edge = (lv_opa_t)(!rise || p < 700 ? 255 : 255 * (1000 - p) / 300);
    d.bg_color = lv_color_mix(lv_color_lighten(accent, 150), accent, edge);
    r = (lv_area_t){a.x1, LV_MAX(level, a.y1), a.x2, level + EDGE_PX - 1};
    if (r.y1 <= r.y2) lv_draw_rect(layer, &d, &r);

    // The digits, cut at the line: white above it, black below. On the way out the real
    // digits show above the line by themselves; only the part still under colour is drawn.
    if (lv_obj_is_hidden(s_digits)) return;
    lv_area_t da;
    lv_obj_get_coords(s_digits, &da);
    lv_draw_label_dsc_t ld;
    lv_draw_label_dsc_init(&ld);
    ld.text = lv_label_get_text(s_digits);
    ld.font = lv_obj_get_style_text_font(s_digits, 0);
    ld.letter_space = lv_obj_get_style_text_letter_space(s_digits, 0);
    ld.opa = s_flood_opa;
    const lv_area_t clip_ori = layer->_clip_area;
    const lv_area_t parts[2] = {{da.x1, da.y1, da.x2, level - 1}, {da.x1, level, da.x2, da.y2}};
    for (int i = rise ? 0 : 1; i < 2; i++) {
        lv_area_t c;
        if (!area_and(&c, &clip_ori, &parts[i]) || !area_and(&c, &c, &da)) continue;
        layer->_clip_area = c;
        ld.color = i == 0 ? lv_color_white() : lv_color_black();
        lv_draw_label(layer, &ld, &da);
    }
    layer->_clip_area = clip_ori;
}

static void flood_cb(void *o, int32_t v)
{
    s_flood_p = v;
    switch (s_flood_kind) {
    case FILL_RISE:  // from the bottom to just off the top
        s_flood_level = H - (H + EDGE_PX) * flood_ease(v) / 1000;
        s_flood_opa = LV_OPA_COVER;
        break;
    case FILL_DRAIN:  // from just off the top to the bottom
        s_flood_level = s_exit_level + (H - s_exit_level) * exit_ease(v) / 1000;
        s_flood_opa = LV_OPA_COVER;
        break;
    case FILL_SINK:  // down to the new tide's line, thinning to nothing over the tide
        s_flood_level = s_exit_level + (HEADER_H - s_exit_level) * exit_ease(v) / 1000;
        s_flood_opa = (lv_opa_t)(255 - 255 * exit_ease(v) / 1000);
        break;
    }
    lv_obj_invalidate(o);
}

static void flood_stop(void)
{
    lv_anim_delete(s_flood, flood_cb);
    s_flooding = false;
    show(s_flood, false);
    lv_obj_set_clickable(s_flood, false);
    lv_obj_set_style_text_opa(s_digits, LV_OPA_COVER, 0);  // the label draws itself again
}

static void flood_done_cb(lv_anim_t *a)
{
    (void)a;
    const bool rise = s_flood_kind == FILL_RISE;
    flood_stop();
    if (rise) {
        lv_obj_set_style_bg_color(s_root, lv_color_hex(s_accent), 0);  // the fill, now the screen
        s_blink = -1;  // the alarm's swell starts from here
    }
}

static void flood_start(fill_kind_t kind)
{
    s_flood_kind = kind;
    s_flooding = kind == FILL_RISE;
    show(s_flood, true);
    if (kind == FILL_RISE) {
        // Under the header and buttons, which it reveals; it draws the digits itself.
        lv_obj_move_to_index(s_flood, lv_obj_get_index(s_tide) + 1);
        lv_obj_set_style_text_opa(s_digits, LV_OPA_TRANSP, 0);
    } else {
        // Over the new screen, hiding what the line has not reached yet, and eating taps
        // meanwhile: a second tap on DISMISS must not land on START underneath.
        lv_obj_move_foreground(s_flood);
        lv_obj_set_clickable(s_flood, true);
    }
    lv_anim_t a;
    lv_anim_init(&a);
    lv_anim_set_var(&a, s_flood);
    lv_anim_set_exec_cb(&a, flood_cb);
    lv_anim_set_values(&a, 0, 1000);
    lv_anim_set_duration(&a, kind == FILL_RISE ? FLOOD_MS : EXIT_MS);
    lv_anim_set_path_cb(&a, lv_anim_path_linear);  // eased in flood_cb
    lv_anim_set_completed_cb(&a, flood_done_cb);
    flood_cb(s_flood, 0);
    lv_anim_start(&a);
}

// ---- ready screen -----------------------------------------------------------------

// The tide's height, as far as a just-started run has risen to it.
static void tide_place(void)
{
    const int32_t h = s_tide_h * s_tide_rise / 1000;
    lv_obj_set_height(s_tide, h > 0 ? h + BLEED_PX : 0);
    lv_obj_set_y(s_tide, H - h);
    lv_obj_set_y(s_pause_line, H - h);
}

static void tide_rise_cb(void *o, int32_t v)
{
    (void)o;
    s_tide_rise = v;
    tide_place();
}

// QUICK SET: an outline in the puck's colour on the tile that matches the time set now.
static void quick_outline(int32_t i)
{
    if (i == s_quick_sel) return;
    s_quick_sel = i;
    for (int k = 0; k < QUICK_COUNT; k++) lv_obj_set_style_border_width(s_quick_tile[k], k == i ? 3 : 0, 0);
}

static void quick_mark(int32_t value)
{
    int32_t i = -1;
    for (int k = 0; k < QUICK_COUNT; k++) {
        if (i < 0 && app_quick_min(k) * 60 == value) i = k;
    }
    quick_outline(i);
}

// A tile's number with "MIN" after it on its baseline, the pair centred. Redrawn only when
// its time changes (the editor, RESET).
static void quick_label(int i)
{
    const int m = app_quick_min(i);
    if (m == s_quick_shown[i]) return;
    s_quick_shown[i] = m;
    const int32_t tw = QUICK_TW, th = QUICK_TH, unit_gap = 6;
    const int32_t fh = lv_font_get_line_height(&kt_digits_56), uh = lv_font_get_line_height(&kt_text_26);
    lv_label_set_text_fmt(s_quick_num[i], "%d", m);
    lv_point_t nsz, usz;
    lv_text_get_size(&nsz, lv_label_get_text(s_quick_num[i]), &kt_digits_56, 0, 0, LV_COORD_MAX, LV_TEXT_FLAG_NONE);
    lv_text_get_size(&usz, "MIN", &kt_text_26, 0, 0, LV_COORD_MAX, LV_TEXT_FLAG_NONE);
    const int32_t x0 = (tw - nsz.x - unit_gap - usz.x) / 2, y0 = (th - fh) / 2;
    lv_obj_set_pos(s_quick_num[i], x0, y0);
    lv_obj_set_pos(s_quick_unit[i], x0 + nsz.x + unit_gap, y0 + (fh - kt_digits_56.base_line) - (uh - kt_text_26.base_line));
}

// The drum follows the finger between values: the column of times moves with it by up to
// half a step, rolls on to the next value, and glides back to rest when the finger lifts.
static void drum_apply(void)
{
    const int32_t v = s_drum_off + s_drum_roll;
    digits_ty_cb(s_digits, v);
    lv_obj_set_style_translate_y(s_ghost_hi, v, 0);
    lv_obj_set_style_translate_y(s_ghost_lo, v, 0);
}

static void drum_off_cb(void *o, int32_t v)
{
    (void)o;
    s_drum_off = v;
    drum_apply();
}

static void drum_roll_cb(void *o, int32_t v)
{
    (void)o;
    s_drum_roll = v;
    drum_apply();
}

// Every button dips under the finger: in by PRESS_DIP_PX all round, its colour shifted. Its
// corners shrink by as much, so the dipped shape runs parallel to the resting one (and to a
// selection outline around it). A filled button takes a darker or lighter fill; an outlined
// one (no fill of its own) takes a faint tint of white, or of black over the alarm colour.
// Call it after the button's radius is set.
static void press_tint(lv_obj_t *b, lv_color_t tint, lv_opa_t opa)
{
    static const lv_style_prop_t props[] = {LV_STYLE_BG_COLOR, LV_STYLE_BG_OPA, LV_STYLE_TRANSFORM_WIDTH,
                                            LV_STYLE_TRANSFORM_HEIGHT, LV_STYLE_RADIUS, 0};
    static lv_style_transition_dsc_t tr;
    static bool tr_ready;
    if (!tr_ready) {
        lv_style_transition_dsc_init(&tr, props, lv_anim_path_ease_out, PRESS_MS, 0, NULL);
        tr_ready = true;
    }
    lv_obj_set_style_transition(b, &tr, 0);
    lv_obj_set_style_transition(b, &tr, LV_STATE_PRESSED);
    lv_obj_set_style_bg_color(b, tint, LV_STATE_PRESSED);
    lv_obj_set_style_bg_opa(b, opa, LV_STATE_PRESSED);
    lv_obj_set_style_transform_width(b, -PRESS_DIP_PX, LV_STATE_PRESSED);
    lv_obj_set_style_transform_height(b, -PRESS_DIP_PX, LV_STATE_PRESSED);
    lv_style_value_t r = {.num = 0};  // the resting radius, even if it is pressed right now
    lv_obj_get_local_style_prop(b, LV_STYLE_RADIUS, &r, LV_PART_MAIN | LV_STATE_DEFAULT);
    lv_obj_set_style_radius(b, LV_MAX(0, r.num - PRESS_DIP_PX), LV_STATE_PRESSED);
}

static void press_feedback(lv_obj_t *b, lv_color_t pressed_bg) { press_tint(b, pressed_bg, LV_OPA_COVER); }

// ---- dock face --------------------------------------------------------------------

// The part of the number under the charge line, again in full colour over the dim one.
static void dock_num_cb(lv_event_t *e)
{
    lv_obj_t *o = lv_event_get_current_target(e);
    lv_layer_t *layer = lv_event_get_layer(e);
    lv_area_t na, ra, c;
    lv_obj_get_coords(o, &na);
    lv_obj_get_content_coords(s_root, &ra);
    const lv_area_t below = {na.x1, ra.y1 + s_dock_level, na.x2, na.y2};
    if (!area_and(&c, &layer->_clip_area, &below)) return;
    lv_draw_label_dsc_t ld;
    lv_draw_label_dsc_init(&ld);
    lv_obj_init_draw_label_dsc(o, LV_PART_MAIN, &ld);  // same font, spacing and opacity
    ld.text = lv_label_get_text(o);
    ld.color = lv_color_hex(s_accent);
    const lv_area_t clip_ori = layer->_clip_area;
    layer->_clip_area = c;
    lv_draw_label(layer, &ld, &na);
    layer->_clip_area = clip_ori;
}

// The number is the gauge: the line sits at its foot when empty and at its top when full,
// so it always runs across the number; the tide fills from there to the bottom.
static void dock_level(int pct)
{
    const int32_t y = pct < 0 ? H : DOCK_NUM_Y + DOCK_NUM_H - LV_CLAMP(0, pct, 100) * DOCK_NUM_H / 100;
    if (y == s_dock_level) return;
    s_dock_level = y;
    show(s_dock_tide, y < H);
    lv_obj_set_pos(s_dock_tide, -BLEED_PX, y);
    lv_obj_set_height(s_dock_tide, H - y + BLEED_PX);
    lv_obj_invalidate(s_dock_num);
}

// ---- paused -----------------------------------------------------------------------

static void line_opa_cb(void *o, int32_t v) { lv_obj_set_style_bg_opa(o, (lv_opa_t)v, 0); }

// The frozen line breathes: slow, so it reads as waiting, not as an alarm.
static void breathe_start(uint32_t delay)
{
    lv_anim_t a;
    lv_anim_init(&a);
    lv_anim_set_var(&a, s_pause_line);
    lv_anim_set_exec_cb(&a, line_opa_cb);
    lv_anim_set_values(&a, BREATHE_LO, BREATHE_HI);
    lv_anim_set_duration(&a, BREATHE_MS);
    lv_anim_set_reverse_duration(&a, BREATHE_MS);
    lv_anim_set_repeat_count(&a, LV_ANIM_REPEAT_INFINITE);
    lv_anim_set_delay(&a, delay);
    lv_anim_set_path_cb(&a, lv_anim_path_ease_in_out);
    line_opa_cb(s_pause_line, BREATHE_LO);
    lv_anim_start(&a);
}

// ---- per-mode layout --------------------------------------------------------------

static mode_t mode_for(const app_view_t *v)
{
    if (v->screen_off && v->state != KT_STATE_ALARMING) return M_OFF;
    if (s_pick_open) return M_PICK;
    if (v->settings_open && v->update_open) return M_UPDATE;
    if (v->settings_open) return s_qedit == QE_TILE ? M_QTILE : s_qedit == QE_GRID ? M_QEDIT : M_SETTINGS;
    if (s_quick_open) return M_QUICK;  // closed by ui_update() unless the ready screen would show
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
    const bool dock = m == M_DOCK, off = m == M_OFF, set = m == M_SETTINGS, pick = m == M_PICK;
    const bool quick = m == M_QUICK, qedit = m == M_QEDIT, qtile = m == M_QTILE, upd = m == M_UPDATE;
    const bool wheel = pick || qtile;  // the minutes wheel: adding time, or a QUICK SET tile

    hold_reset();  // a half-held cancel never carries over to the next time the button shows
    s_repeat_until = lv_tick_get();
    s_exit_level = s_flooding ? s_flood_level : -EDGE_PX;
    flood_stop();
    swell_stop();
    // The time ran out with the screen in view, or the alarm switched it on: rise in.
    // Back from the picker, or after a reset, the alarm is simply there.
    const bool flood = alarm && (is_run_mode(s_mode) || s_mode == M_OFF || (s_mode == M_PICK && !pick_alarm()));
    // Leaving the alarm: dismissed (to the ready screen) or snoozed (to the new run).
    const bool drain = s_mode == M_ALARM && ready, sink = s_mode == M_ALARM && run;

    // Pausing or resuming (by touch or PWR, locked or not) animates; every other change
    // of screen is instant.
    const bool paused = m == M_PAUSED;
    const bool glide_now = (paused && is_run_mode(s_mode)) || (is_run_mode(m) && s_mode == M_PAUSED);
    // START (touch or PWR): the tide rises in under the time, the ready controls fade.
    const bool starting = s_mode == M_READY && is_run_mode(m);
    const bool dock_fade = (dock && s_mode == M_READY) || (ready && s_mode == M_DOCK);
    const int dock_opa = lv_obj_is_hidden(s_dock_num) ? 0 : lv_obj_get_style_opa(s_dock_num, 0);
    static lv_obj_t *const *const k_faders[] = {&s_hdr, &s_primary, &s_primary_lbl, &s_secondary, &s_pair, &s_unlock_hint,
                                                &s_unlock_bar, &s_quick_btn, &s_start, &s_ghost_hi, &s_ghost_lo,
                                                &s_pause_line, &s_resume_hint, &s_id, &s_dock_num, &s_dock_batt,
                                                &s_dock_tide};
    for (size_t i = 0; i < sizeof k_faders / sizeof k_faders[0]; i++) settle(*k_faders[i]);
    lv_anim_delete(s_digits, opa_cb);
    lv_obj_set_style_opa(s_digits, LV_OPA_COVER, 0);
    lv_anim_delete(s_drum, drum_off_cb);
    lv_anim_delete(s_drum, drum_roll_cb);
    s_drum_roll = 0;
    s_quick_sel = -2;
    // Back from QUICK SET with a new time: it rolls in (in ui_update). Otherwise nothing rolls.
    s_roll_dir = ready && s_mode == M_QUICK ? s_quick_roll : 0;
    s_quick_roll = 0;
    lv_anim_delete(s_tide, tide_rise_cb);
    s_tide_rise = 1000;
    lv_anim_delete(s_pause_line, line_opa_cb);
    lv_anim_delete(s_digits, digit_mix_cb);
    lv_anim_delete(s_tide, tide_cb);
    lv_anim_delete(s_primary, primary_h_cb);
    s_glide_digits = glide_now || starting;
    s_drum_off = 0;  // the digits' own offset carries over into their glide; the ghosts go

    lv_obj_set_style_bg_color(s_root, alarm && !flood ? lv_color_hex(s_accent) : lv_color_black(), 0);
    show(s_id, !dock && !off);
    lv_obj_set_style_text_color(s_id, alarm ? lv_color_black() : lv_color_hex(s_accent), 0);
    show(s_hdr, !dock && !off);
    show(s_tide, run || m == M_PAUSED);
    show(s_ghost_hi, ready);
    show(s_ghost_lo, ready);
    show(s_drum, ready);
    show(s_digits, !dock && !off && !set && !wheel && !quick && !qedit && !upd);
    for (int i = 0; i < QUICK_COUNT; i++) show(s_quick_tile[i], quick || qedit);
    show(s_quick_back, quick);
    show(s_qedit_btn[0], qedit);
    show(s_qedit_btn[1], qedit);
    show(s_pick_band, wheel);
    show(s_roller, wheel);
    show(s_pick_fade[0], wheel);
    show(s_pick_fade[1], wheel);
    show(s_pick_note, wheel);
    show(s_pick_btn[0], wheel);
    show(s_pick_btn[1], wheel);
    if (wheel) lv_label_set_text(s_pick_lbl[1], qtile ? "SAVE" : "ADD");
    show(s_set_info, set);
    show(s_set_list, set);
    show(s_upd_hint, upd);
    show(s_upd_addr, upd);
    show(s_upd_cap, upd);
    show(s_upd_code, upd);
    show(s_upd_bar, upd);
    show(s_upd_msg, upd);
    show(s_upd_ver, upd);
    show(s_upd_back, upd);
    if (set && s_mode != M_QEDIT && s_mode != M_UPDATE) lv_obj_scroll_to_y(s_set_list, 0, LV_ANIM_OFF);  // opened: from the top
    show(s_set_done, set);
    show(s_quick_btn, ready);
    show(s_start, ready);
    show(s_unlock_hint, m == M_RUN_LOCKED);
    show(s_unlock_bar, m == M_RUN_LOCKED);
    show(s_primary, m == M_PAUSED || m == M_RUN_LIVE);
    show(s_secondary, m == M_PAUSED);
    show(s_pause_line, m == M_PAUSED);
    show(s_resume_hint, m == M_PAUSED);
    show(s_pair, alarm || m == M_RUN_LIVE);
    show(s_dismiss, alarm);
    show(s_dock_num, dock);
    show(s_dock_tide, dock && s_dock_level < H);
    show(s_dock_batt, dock);
    show(s_shield, m == M_RUN_LOCKED || dock || off);

    if (glide_now) glide(s_digits, digit_mix_cb, s_digit_mix, paused ? 255 : 0, TRANS_MS, 0);
    else if (alarm) lv_obj_set_style_text_color(s_digits, lv_color_black(), 0);
    else digit_mix_cb(s_digits, paused ? 255 : 0);
    lv_obj_align(s_ghost_hi, LV_ALIGN_TOP_MID, 0, 54);
    lv_obj_align(s_ghost_lo, LV_ALIGN_TOP_MID, 0, 238);
    s_digits_small = s_alarm_tight = s_hint_lit = -1;  // fonts and spacing are applied with the first text
    s_digits_w = -1;  // a new screen places its time at once
    lv_anim_delete(s_digits, digits_tx_cb);
    digits_tx_cb(s_digits, 0);
    if (alarm && !(s_mode == M_PICK && pick_alarm())) {
        s_alarm_since = lv_tick_get();
        // A finger already on a running control or a picker row belongs to the old screen.
        for (lv_indev_t *in = lv_indev_get_next(NULL); in; in = lv_indev_get_next(in)) {
            if (lv_indev_get_state(in) == LV_INDEV_STATE_PRESSED) lv_indev_wait_release(in);
        }
    }

    // "DONE" on the alarm is the one status word that has to carry: bold, a size up.
    lv_obj_set_style_text_font(s_hdr, alarm ? &kt_text_34 : &kt_text_26, 0);
    lv_obj_align(s_hdr, LV_ALIGN_TOP_RIGHT, -22, alarm ? 10 : 18);

    if (run || paused) {
        lv_obj_set_style_border_color(s_tide, lv_color_hex(s_accent), 0);
        if (glide_now) glide(s_tide, tide_cb, s_tide_mix, paused ? 255 : 0, TRANS_MS, 0);
        else tide_cb(s_tide, paused ? 255 : 0);
    }

    if (m == M_PAUSED) {
        style_filled(s_primary, s_primary_lbl, s_accent, 0x000000);
        lv_obj_set_pos(s_primary, 16, 284);
        lv_label_set_text(s_primary_lbl, "RESUME");
        style_outline(s_secondary, s_secondary_lbl, C_OUTLINE, C_DIM);
    } else if (m == M_RUN_LIVE) {
        style_filled(s_primary, s_primary_lbl, s_accent, 0x000000);
        lv_obj_set_pos(s_primary, 16, 284);
        lv_label_set_text(s_primary_lbl, "PAUSE");
        lv_obj_set_pos(s_pair, 16, 364);
        lv_obj_set_height(s_pair, 64);
        for (int i = 0; i < 3; i++) {
            lv_obj_set_height(s_pair_btn[i], 64);
            style_outline(s_pair_btn[i], s_pair_lbl[i], C_OUTLINE, C_TEXT);
            press_tint(s_pair_btn[i], lv_color_white(), 40);
        }
    } else if (alarm) {
        lv_obj_set_pos(s_pair, 16, 222);
        lv_obj_set_height(s_pair, 70);
        for (int i = 0; i < 3; i++) {
            lv_obj_set_height(s_pair_btn[i], 70);
            style_outline(s_pair_btn[i], s_pair_lbl[i], 0x000000, 0x000000);
            press_tint(s_pair_btn[i], lv_color_black(), 60);  // a shadow on the alarm colour
        }
    }
    if (paused || m == M_RUN_LIVE) {
        const int32_t h = paused ? 76 : 68;
        // PAUSE <-> RESUME: the same button, so it stays and only grows or shrinks, and its
        // new word fades in. Coming from the locked screen it is new: it fades in whole.
        if (glide_now && (s_mode == M_RUN_LIVE || s_mode == M_PAUSED)) {
            glide(s_primary, primary_h_cb, s_primary_h, h, TRANS_MS, 0);
            fade_in(s_primary_lbl);
        } else {
            primary_h_cb(s_primary, h);
            if (glide_now) fade_in(s_primary);
        }
    }
    if (paused) breathe_start(glide_now ? TRANS_MS : 0);
    if (glide_now) {
        if (paused) {
            fade_in(s_pause_line);  // the grey line takes over as the colour line fades
            fade_in_after(s_resume_hint, TRANS_FADE_DELAY_MS * 2);
        } else {
            fade_out(s_pause_line);
        }
        if (paused) fade_in(s_secondary);
        if (m == M_RUN_LIVE) fade_in(s_pair);
        if (m == M_RUN_LOCKED) {
            fade_in(s_unlock_hint);
            fade_in(s_unlock_bar);
        }
        fade_in(s_hdr);  // "PAUSED" / "ready at ..." comes with the new state
    }
    for (size_t i = 0; i < CACHE_SLOTS; i++) snprintf(s_cache[i], sizeof s_cache[i], "\x01");  // force fresh text
    s_hdr_color = s_banner_color = s_upd_msg_color = NO_COLOR;
    s_upd_fill_w = -1;
    s_blink = -1;
    if (starting) {
        s_tide_h = 0;  // the first ui_update gives the real height; until then, nothing
        glide_ex(s_tide, tide_rise_cb, 0, 1000, START_MS, 0, lv_anim_path_ease_out, NULL);
        fade_out(s_quick_btn);
        fade_out(s_start);
        fade_out(s_ghost_hi);
        fade_out(s_ghost_lo);
        fade_in(s_hdr);
        if (m == M_RUN_LOCKED) {  // where START was: only once it has gone
            fade_in_after(s_unlock_hint, TRANS_FADE_MS * 3 / 4);
            fade_in_after(s_unlock_bar, TRANS_FADE_MS * 3 / 4);
        }
    }
    if (dock_fade) {
        // Use complementary opacities. A pickup during the fade starts at the current mix;
        // the charge line stays aligned with the two-tone number for the entire transition.
        lv_obj_t *objects[] = {s_digits, s_id, s_hdr, s_ghost_hi, s_ghost_lo, s_quick_btn, s_start,
                               s_dock_num, s_dock_batt, s_dock_tide};
        for (size_t i = 0; i < sizeof objects / sizeof objects[0]; i++) {
            lv_obj_t *o = objects[i];
            const bool face = o == s_dock_num || o == s_dock_batt || o == s_dock_tide;
            const int from = face ? dock_opa : 255 - dock_opa;
            const int to = face == dock ? 255 : 0;
            const uint32_t ms = (dock ? DOCK_FADE_MS : TRANS_FADE_MS) * LV_ABS(to - from) / 255;
            show(o, o != s_dock_tide || s_dock_level < H);
            glide_ex(o, opa_cb, from, to, LV_MAX(ms, 1), 0, lv_anim_path_ease_in_out, to ? NULL : fade_out_done);
        }
    }
    if (flood) flood_start(FILL_RISE);
    else if (drain) flood_start(FILL_DRAIN);
    else if (sink) flood_start(FILL_SINK);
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
        // Same screen, the time just went from 59:59 to 1h00 (or back): the smaller face
        // sits a little lower, so glide there instead of jumping. (Not on the ready screen,
        // where the drum's own offset is in charge of the digits.)
        const bool same_screen = s_digits_small >= 0 && m != M_READY;
        s_digits_small = small;
        lv_obj_set_style_text_font(s_digits, small ? &kt_digits_150 : &kt_digits_168, 0);
        const int32_t y = alarm ? 56 : (m == M_PAUSED ? 70 : m == M_READY ? 104 : 96) + (small ? 12 : 0);
        lv_obj_align(s_digits, LV_ALIGN_TOP_MID, 0, y);
        // Pause <-> run: start from where the digits are on screen now and glide to the
        // new place. Anything else moves them at once.
        if ((s_glide_digits || same_screen) && s_digits_y >= 0 && s_digits_y + s_digits_ty != y) {
            glide(s_digits, digits_ty_cb, s_digits_y + s_digits_ty - y, 0, TRANS_MS, 0);
        } else {
            lv_anim_delete(s_digits, digits_ty_cb);
            digits_ty_cb(s_digits, 0);
        }
        s_digits_y = y;
    }
    s_glide_digits = false;
    if (tight != s_alarm_tight) {
        s_alarm_tight = tight;
        lv_obj_set_style_text_letter_space(s_digits, tight ? -6 : alarm ? -3 : -2, 0);
    }
    // The digits are all one width, so the time only changes width when it gains or loses a
    // character (10:00 -> 9:59, 59:59 -> 1h00, -9:59 -> -10:00). Centred, that would jump
    // the whole time sideways by half a digit at once. Instead the new text starts with its
    // right end where the old one was, so the seconds stay put as they change, and glides
    // back to centre.
    if (strcmp(s_cache[0], text) != 0) {
        lv_point_t sz;
        lv_text_get_size(&sz, text, lv_obj_get_style_text_font(s_digits, 0), lv_obj_get_style_text_letter_space(s_digits, 0),
                         0, LV_COORD_MAX, LV_TEXT_FLAG_NONE);
        if (s_digits_w >= 0 && sz.x != s_digits_w) {
            // ...as far as the screen allows: a time that fills the width (-10:00 on the
            // alarm) cannot move far without leaving it.
            const int32_t room = LV_MAX(0, (W - sz.x) / 2 - 4);
            const int32_t from = LV_CLAMP(-room, s_digits_tx + (s_digits_w - sz.x) / 2, room);
            if (from != 0) glide(s_digits, digits_tx_cb, from, 0, RECENTRE_MS, 0);
        }
        s_digits_w = sz.x;
    }
    set_text(s_digits, 0, text);
}

// ---- public -----------------------------------------------------------------------

void ui_create(const app_view_t *v)
{
    s_mode = M_NONE;
    s_run_id = v->run_id;
    s_live_until = lv_tick_get();
    s_hint_until = s_repeat_until = lv_tick_get();
    s_dock_level = H;
    s_pick_last = PICK_DEFAULT_MIN;
    s_digits_y = -1;  // fresh objects (also after a reset): nothing to glide from
    s_digits_ty = s_digits_tx = s_digit_mix = s_tide_mix = s_primary_h = 0;
    s_digits_w = -1;
    s_glide_digits = false;
    s_pick_open = false;
    s_quick_open = false;
    s_quick_roll = 0;
    s_qedit = QE_OFF;
    s_qedit_mark = -1;
    s_flooding = false;
    build(v);
    ui_update(v);
}

void ui_update(const app_view_t *v)
{
    const char *fault = v->power.charger_fault ? "CHECK CHARGER" : v->save_failed ? "CHANGES NOT SAVED" : NULL;
    if (!s_root) return;

    if (v->run_id != s_run_id) {
        s_run_id = v->run_id;
        pick_close();
        s_live_until = s_hint_until = lv_tick_get();
        s_shield_tracking = false;
    } else if (s_mode == M_RUN_LIVE) {
        // Include a finger still down or sliding across the screen, before a button clicks.
        const uint32_t last_touch = lv_tick_get() - lv_display_get_inactive_time(NULL);
        const uint32_t until = last_touch + UNLOCK_HOLD_MS;
        if (tick_before(s_live_until, until)) s_live_until = until;
    }
    // The picker belongs to the moment it was opened in: if the timer moves on (runs out,
    // PWR pauses or dismisses), the screen goes dark, or nobody touches it, it closes.
    if (s_pick_open && (v->state != s_pick_state || v->screen_off || lv_tick_get() - s_pick_touch >= PICK_IDLE_MS)) {
        pick_close();
    }
    // QUICK SET lives on the ready screen: anything that would leave it (a start by PWR or
    // BOOT, Settings, the dock face, the screen going dark) closes it, as does 10 s untouched.
    if (s_quick_open && (v->screen_off || v->settings_open || v->dock_face ||
                         (v->state != KT_STATE_IDLE && v->state != KT_STATE_SETTING && v->state != KT_STATE_DISMISSED) ||
                         lv_display_get_inactive_time(NULL) >= QUICK_IDLE_MS)) {
        quick_close();
    }

    if (!v->settings_open) s_qedit = QE_OFF;  // the editor lives inside Settings
    for (int i = 0; i < QUICK_COUNT; i++) quick_label(i);

    const mode_t m = mode_for(v);
    if (m != s_mode) {
        enter_mode(m);
        s_mode = m;
    }
    lv_obj_set_pos(s_root, v->shift_x - BLEED_PX, v->shift_y - BLEED_PX);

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
        // Back from QUICK SET: the new time rolls in from the side it sits on (larger below).
        if (s_roll_dir) {
            glide_ex(s_digits, digits_ty_cb, s_roll_dir * ROLL_PX, 0, ROLL_MS, 0, lv_anim_path_ease_out, NULL);
            glide_ex(s_digits, opa_cb, LV_OPA_TRANSP, LV_OPA_COVER, ROLL_MS, 0, lv_anim_path_ease_out, NULL);
        }
        s_roll_dir = 0;
        if (v->battery_empty) {
            snprintf(buf, sizeof buf, "EMPTY: PUT ON DOCK");
            hdr_color(C_WARN);
        } else if (v->low_battery) {
            snprintf(buf, sizeof buf, "LOW BATTERY");
            hdr_color(C_WARN);
        } else if (fault) {
            snprintf(buf, sizeof buf, "%s", fault);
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
        } else if (fault) {
            snprintf(buf, sizeof buf, "%s", fault);
            hdr_color(C_WARN);
        } else if (m == M_PAUSED) {
            // How long it has been paused, counting from the press, so a forgotten pause
            // stands out: "PAUSED 0:07", "PAUSED 12:40", then "PAUSED 1h05".
            const int32_t ps = v->paused_s;
            if (ps < 3600) snprintf(buf, sizeof buf, "PAUSED %d:%02d", (int)(ps / 60), (int)(ps % 60));
            else snprintf(buf, sizeof buf, "PAUSED %dh%02d", (int)(ps / 3600), (int)(ps / 60 % 60));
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
        if (m == M_PAUSED) {  // what resuming would mean, moving later as the pause goes on
            if (v->resume_valid) {
                kt_format_clock(v->resume_hour, v->resume_min, v->clock_24h, t, sizeof t);
                snprintf(buf, sizeof buf, "resume now, ready at %s", t);
            } else {
                buf[0] = 0;
            }
            set_text(s_resume_hint, 4, buf);
        }
        s_tide_h = (1000 - v->progress_pm) * (H - HEADER_H) / 1000;
        tide_place();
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
        if (!s_flooding && s_blink < 0) {  // the swell runs by itself from here
            s_blink = 1;
            swell_start();
        }
        break;
    }
    case M_DOCK: {
        if (fault) {
            snprintf(buf, sizeof buf, "%s", fault);
        } else if (v->missed_valid) {
            kt_format_clock(v->missed_hour, v->missed_min, v->clock_24h, t, sizeof t);
            snprintf(buf, sizeof buf, "rang at %s", t);
        } else if (v->power.charge_done) {
            snprintf(buf, sizeof buf, LV_SYMBOL_CHARGE " full");
        } else if (v->power.battery_pct < 0) {
            snprintf(buf, sizeof buf, "on dock");
        } else {
            snprintf(buf, sizeof buf, LV_SYMBOL_CHARGE " %d %%", v->power.battery_pct);
        }
        set_text(s_dock_batt, 4, buf);
        dock_level(v->power.charge_done ? 100 : v->power.battery_pct);
        break;
    }
    case M_SETTINGS: {
        const char *clock = v->time_valid ? "OK" : "NOT SET";
        if (v->power.battery_pct < 0) snprintf(buf, sizeof buf, "PUCK %d  -  CLOCK %s", v->puck->id, clock);
        else snprintf(buf, sizeof buf, "PUCK %d  -  %d%%  -  CLOCK %s", v->puck->id, v->power.battery_pct, clock);
        set_text(s_set_info, 4, buf);
        set_text(s_hdr, 3, v->battery_empty ? "EMPTY: PUT ON DOCK" : fault ? fault : "SETTINGS");
        hdr_color(v->battery_empty || fault ? C_WARN : s_accent);
        for (int i = 0; i < APP_SET_COUNT; i++) set_text(s_set_val[i], 6 + i, app_setting_value((app_setting_t)i));
        break;
    }
    case M_QUICK: {
        s_quick_ready = v->ready_s;
        quick_mark(v->ready_s);
        set_text(s_hdr, 3, v->battery_empty ? "EMPTY: PUT ON DOCK" : fault ? fault : "QUICK SET");
        hdr_color(v->battery_empty || fault ? C_WARN : s_accent);
        break;
    }
    case M_UPDATE: {
        const hal_update_status_t *u = &v->update;
        const bool up = u->phase == HAL_UPDATE_WAITING || u->phase == HAL_UPDATE_RECEIVING ||
                        (u->phase == HAL_UPDATE_FAILED && u->address[0]);
        set_text(s_hdr, 3, v->battery_empty ? "EMPTY: PUT ON DOCK" : fault ? fault : "FIRMWARE UPDATE");
        hdr_color(v->battery_empty || fault ? C_WARN : s_accent);
        set_text(s_upd_hint, UPD_SLOT, up ? "ON A PHONE OR LAPTOP\nON THE SAME WI-FI, OPEN" : "");
        if (up) snprintf(buf, sizeof buf, "http://%s", u->address);
        else buf[0] = 0;
        set_text(s_upd_addr, UPD_SLOT + 1, buf);
        show(s_upd_cap, up);
        set_text(s_upd_code, UPD_SLOT + 2, up ? u->code : "");
        const bool recv = u->phase == HAL_UPDATE_RECEIVING || u->phase == HAL_UPDATE_RESTARTING;
        show(s_upd_bar, recv);
        const int32_t fill_w = recv ? (W - 44) * u->percent / 100 : 0;
        if (fill_w != s_upd_fill_w) {
            s_upd_fill_w = fill_w;
            lv_obj_set_width(s_upd_fill, fill_w);
        }
        uint32_t msg_color = C_TEXT;
        switch (u->phase) {
        case HAL_UPDATE_JOINING: snprintf(buf, sizeof buf, "JOINING WI-FI..."); break;
        case HAL_UPDATE_WAITING: snprintf(buf, sizeof buf, "WAITING FOR THE FILE"); break;
        case HAL_UPDATE_RECEIVING: snprintf(buf, sizeof buf, "RECEIVING %d %%", u->percent); break;
        case HAL_UPDATE_RESTARTING: snprintf(buf, sizeof buf, "DONE. RESTARTING..."); break;
        case HAL_UPDATE_FAILED:
            snprintf(buf, sizeof buf, "%s", u->message);
            msg_color = C_WARN;
            break;
        default: buf[0] = 0; break;
        }
        set_text(s_upd_msg, UPD_SLOT + 3, buf);
        if (msg_color != s_upd_msg_color) {
            s_upd_msg_color = msg_color;
            lv_obj_set_style_text_color(s_upd_msg, lv_color_hex(msg_color), 0);
        }
        snprintf(buf, sizeof buf, "NOW %s", u->version);
        set_text(s_upd_ver, UPD_SLOT + 4, buf);
        show(s_upd_back, !recv);  // an upload in progress cannot be left
        break;
    }
    case M_QEDIT: {
        quick_outline(s_qedit_mark);
        set_text(s_hdr, 3, v->battery_empty ? "EMPTY: PUT ON DOCK" : fault ? fault : "EDIT QUICK SET");
        hdr_color(v->battery_empty || fault ? C_WARN : s_accent);
        break;
    }
    case M_QTILE:
    case M_PICK: {
        const int32_t row = pick_centre_row();
        if (row != s_pick_centre) {
            if (s_pick_centre >= 0) click_tick();  // a detent as each row crosses the band
            s_pick_centre = row;
        }
        if (m == M_QTILE) {
            snprintf(buf, sizeof buf, "TILE %d", s_qedit_tile + 1);
            set_text(s_hdr, 3, v->battery_empty ? "EMPTY: PUT ON DOCK" : fault ? fault : buf);
            hdr_color(v->battery_empty || fault ? C_WARN : s_accent);
            snprintf(buf, sizeof buf, "was %d min", app_quick_min(s_qedit_tile));
            set_text(s_pick_note, 4, buf);
            break;
        }
        set_text(s_hdr, 3, pick_alarm() ? "SNOOZE" : "ADD TIME");
        hdr_color(s_accent);
        if (pick_alarm()) {
            snprintf(buf, sizeof buf, "alarm quiet while you choose");
        } else {
            int32_t total = v->display_s + (row + 1) * 60;
            if (total > KT_MAX_DURATION_S) total = KT_MAX_DURATION_S;
            kt_format_duration(total, t, sizeof t);
            snprintf(buf, sizeof buf, "new time %s", t);
        }
        set_text(s_pick_note, 4, buf);
        break;
    }
    default: break;
    }

    // A banner or a battery notice can light a sleeping screen. The first touch just wakes.
    if (m == M_READY || m == M_PAUSED) {
        s_wake_only = v->wake_only;
        show(s_shield, s_wake_only);
    } else {
        s_wake_only = false;
    }

    const bool banner = v->peer_id && !fault && !v->battery_empty && m != M_ALARM && m != M_SETTINGS &&
                        m != M_QEDIT && m != M_QTILE && m != M_UPDATE && m != M_OFF;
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
