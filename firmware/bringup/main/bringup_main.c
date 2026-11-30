// Phase 0 bring-up: one test page per peripheral.
//
// Navigation: tap the tab names at the top, or long-press BOOT for the next page.
// Every page and what to check is listed in README.md, "Test on hardware".

#include <inttypes.h>
#include <math.h>
#include <stdio.h>
#include <string.h>

#include "board.h"
#include "bsp/esp-bsp.h"
#include "esp_chip_info.h"
#include "esp_heap_caps.h"
#include "esp_log.h"
#include "esp_system.h"
#include "esp_timer.h"
#include "lvgl.h"

static const char *TAG = "bringup";

enum { PG_INFO, PG_LCD, PG_TOUCH, PG_KEYS, PG_POWER, PG_SOUND, PG_IMU, PG_RTC, PG_COUNT };
static const char *k_tab_names[PG_COUNT] = {"Info", "LCD", "Touch", "Keys", "Pwr", "Snd", "IMU", "RTC"};

static lv_obj_t *s_tv;
static lv_obj_t *s_page[PG_COUNT];

#define C_OK lv_color_hex(0x3ddc84)
#define C_BAD lv_color_hex(0xff5252)
#define C_DIM lv_color_hex(0x8a8a8a)

// ---- helpers ----------------------------------------------------------------------

static lv_obj_t *label(lv_obj_t *parent, const lv_font_t *font, const char *text)
{
    lv_obj_t *l = lv_label_create(parent);
    lv_obj_set_style_text_font(l, font, 0);
    lv_label_set_text(l, text);
    lv_obj_set_width(l, lv_pct(100));
    lv_label_set_long_mode(l, LV_LABEL_LONG_WRAP);
    return l;
}

static lv_obj_t *button(lv_obj_t *parent, const char *text, lv_event_cb_t cb, lv_event_code_t code,
                        void *user)
{
    lv_obj_t *b = lv_button_create(parent);
    lv_obj_set_size(b, lv_pct(100), 64);
    lv_obj_t *l = lv_label_create(b);
    lv_obj_set_style_text_font(l, &lv_font_montserrat_24, 0);
    lv_label_set_text(l, text);
    lv_obj_center(l);
    lv_obj_add_event_cb(b, cb, code, user);
    return b;
}

static void column(lv_obj_t *page)
{
    lv_obj_set_flex_flow(page, LV_FLEX_FLOW_COLUMN);
    lv_obj_set_style_pad_row(page, 10, 0);
    lv_obj_set_style_pad_all(page, 12, 0);
}

static const char *ok_str(esp_err_t e) { return e == ESP_OK ? "OK" : esp_err_to_name(e); }

// Rolling event log shared by the Keys and Power pages.
#define LOG_LINES 7
static char s_log[LOG_LINES][48];
static int s_log_head;
static lv_obj_t *s_keys_log, *s_power_log;

static void log_event(const char *what)
{
    const int64_t ms = esp_timer_get_time() / 1000;
    snprintf(s_log[s_log_head], sizeof s_log[0], "%6.1fs  %s", ms / 1000.0, what);
    s_log_head = (s_log_head + 1) % LOG_LINES;
    char buf[LOG_LINES * 48 + 8] = "";
    for (int i = 0; i < LOG_LINES; i++) {
        const char *line = s_log[(s_log_head + LOG_LINES - 1 - i) % LOG_LINES];
        if (!line[0]) continue;
        strcat(buf, line);
        strcat(buf, "\n");
    }
    if (s_keys_log) lv_label_set_text(s_keys_log, buf);
    if (s_power_log) lv_label_set_text(s_power_log, buf);
    ESP_LOGI(TAG, "event: %s", what);
}

// ---- Info ---------------------------------------------------------------------------

static lv_obj_t *s_info;

static const char *i2c_name(uint8_t a)
{
    switch (a) {
    case BOARD_I2C_ADDR_TOUCH_CST820: return "CST820 touch (V2)";
    case BOARD_I2C_ADDR_ES8311: return "ES8311 codec";
    case BOARD_I2C_ADDR_EXPANDER: return "TCA9554 expander";
    case BOARD_I2C_ADDR_AXP2101: return "AXP2101 PMIC";
    case BOARD_I2C_ADDR_TOUCH_FT3168: return "FT3168 touch (V1)";
    case BOARD_I2C_ADDR_PCF85063: return "PCF85063 RTC";
    case BOARD_I2C_ADDR_QMI8658: return "QMI8658 IMU";
    default: return "unknown";
    }
}

static void info_refresh(void)
{
    const board_init_report_t *r = board_init_report();
    uint8_t found[16];
    const int n = board_i2c_scan(found, 16);
    char buf[640];
    int len = snprintf(buf, sizeof buf,
                       "Init: exp %s, pmic %s\nrtc %s, imu %s, audio %s\n\nI2C devices (%d):\n",
                       ok_str(r->expander), ok_str(r->pmic), ok_str(r->rtc), ok_str(r->imu),
                       ok_str(r->audio), n);
    for (int i = 0; i < n && len < (int)sizeof buf - 40; i++) {
        len += snprintf(buf + len, sizeof buf - len, "  0x%02X  %s\n", found[i], i2c_name(found[i]));
    }
    snprintf(buf + len, sizeof buf - len, "\nHeap %u KB, PSRAM %u KB free\nReset: %d",
             (unsigned)(heap_caps_get_free_size(MALLOC_CAP_INTERNAL) / 1024),
             (unsigned)(heap_caps_get_free_size(MALLOC_CAP_SPIRAM) / 1024), (int)esp_reset_reason());
    lv_label_set_text(s_info, buf);
}

static void info_rescan_cb(lv_event_t *e)
{
    (void)e;
    info_refresh();
}

static void build_info(lv_obj_t *p)
{
    column(p);
    label(p, &lv_font_montserrat_24, "Kitchen puck bring-up");
    s_info = label(p, &lv_font_montserrat_20, "");
    button(p, "Rescan I2C", info_rescan_cb, LV_EVENT_CLICKED, NULL);
    info_refresh();
}

// ---- LCD ----------------------------------------------------------------------------

static void brightness_cb(lv_event_t *e)
{
    board_display_brightness((int)lv_slider_get_value(lv_event_get_target(e)));
}

static void lcd_wake_cb(lv_timer_t *t)
{
    board_display_sleep(false);
    log_event("display woke");
    lv_timer_delete(t);
}

static void lcd_sleep_cb(lv_event_t *e)
{
    (void)e;
    log_event("display sleep 3 s");
    board_display_sleep(true);
    lv_timer_create(lcd_wake_cb, 3000, NULL);
}

static void build_lcd(lv_obj_t *p)
{
    lv_obj_set_style_pad_all(p, 0, 0);
    lv_obj_set_scrollable(p, false);

    // Colour bars: any wrong order means a colour-swap or byte-order problem.
    static const uint32_t bars[] = {0xff0000, 0x00ff00, 0x0000ff, 0xffffff, 0x000000};
    static const char *names[] = {"R", "G", "B", "W", "K"};
    for (int i = 0; i < 5; i++) {
        lv_obj_t *b = lv_obj_create(p);
        lv_obj_remove_style_all(b);
        lv_obj_set_style_bg_opa(b, LV_OPA_COVER, 0);
        lv_obj_set_style_bg_color(b, lv_color_hex(bars[i]), 0);
        lv_obj_set_size(b, lv_pct(20), 140);
        lv_obj_set_pos(b, lv_pct(i * 20), 8);
        lv_obj_t *l = lv_label_create(b);
        lv_label_set_text(l, names[i]);
        lv_obj_set_style_text_color(l, lv_color_hex(i == 3 ? 0x000000 : 0xffffff), 0);
        lv_obj_align(l, LV_ALIGN_BOTTOM_MID, 0, -4);
    }

    lv_obj_t *l = label(p, &lv_font_montserrat_20, "Brightness");
    lv_obj_set_pos(l, 12, 160);
    lv_obj_t *s = lv_slider_create(p);
    lv_obj_set_size(s, lv_pct(85), 36);
    lv_obj_set_pos(s, lv_pct(7), 200);
    lv_slider_set_range(s, 0, 100);
    lv_slider_set_value(s, 100, LV_ANIM_OFF);
    lv_obj_add_event_cb(s, brightness_cb, LV_EVENT_VALUE_CHANGED, NULL);

    lv_obj_t *b = button(p, "Sleep panel 3 s", lcd_sleep_cb, LV_EVENT_CLICKED, NULL);
    lv_obj_set_size(b, lv_pct(85), 64);
    lv_obj_set_pos(b, lv_pct(7), 260);
}

// Edge bands on the top layer: 4 px red at the very edge, then 4 px green, then 4 px
// blue. The outermost colour visible on each edge says how many pixels that edge hides
// (red: none, green: 1-4, blue: 5-8, none: more), so a wrong panel gap shows as one
// side starting on a different colour than the other.
static void build_frame(void)
{
    static const uint32_t band[] = {0xff0000, 0x00ff00, 0x0000ff};
    for (int i = 0; i < 3; i++) {
        const int inset = 4 * i;
        lv_obj_t *f = lv_obj_create(lv_layer_top());
        lv_obj_remove_style_all(f);
        lv_obj_set_pos(f, inset, inset);
        lv_obj_set_size(f, BSP_LCD_H_RES - 2 * inset, BSP_LCD_V_RES - 2 * inset);
        lv_obj_set_style_border_width(f, 4, 0);
        lv_obj_set_style_border_color(f, lv_color_hex(band[i]), 0);
        lv_obj_set_style_border_opa(f, LV_OPA_COVER, 0);
        lv_obj_set_clickable(f, false);
    }
}

// ---- Touch --------------------------------------------------------------------------

#define MAX_DOTS 120
static lv_obj_t *s_dots[MAX_DOTS];
static int s_dot_next;
static lv_obj_t *s_touch_label;
// Dots and targets live on a full-screen overlay on the top layer, so their positions are
// plain screen pixels (a page's children are placed inside its padding, which would shift
// them off the touch point). Shown only while the Touch page is active.
static lv_obj_t *s_touch_overlay;
static lv_coord_t s_min_x = 9999, s_min_y = 9999, s_max_x = -1, s_max_y = -1;

static void touch_cb(lv_event_t *e)
{
    (void)e;
    lv_point_t pt;
    lv_indev_get_point(lv_indev_active(), &pt);
    if (pt.x < s_min_x) s_min_x = pt.x;
    if (pt.y < s_min_y) s_min_y = pt.y;
    if (pt.x > s_max_x) s_max_x = pt.x;
    if (pt.y > s_max_y) s_max_y = pt.y;

    lv_obj_t *d = s_dots[s_dot_next];
    if (!d) {
        d = lv_obj_create(s_touch_overlay);
        lv_obj_remove_style_all(d);
        lv_obj_set_size(d, 10, 10);
        lv_obj_set_style_radius(d, LV_RADIUS_CIRCLE, 0);
        lv_obj_set_style_bg_opa(d, LV_OPA_COVER, 0);
        lv_obj_set_style_bg_color(d, lv_color_hex(0xffb300), 0);
        lv_obj_set_clickable(d, false);
        s_dots[s_dot_next] = d;
    }
    lv_obj_set_pos(d, pt.x - 5, pt.y - 5);
    s_dot_next = (s_dot_next + 1) % MAX_DOTS;

    lv_label_set_text_fmt(s_touch_label, "x %d  y %d\nseen x %d..%d  y %d..%d\n(screen %dx%d)", (int)pt.x,
                          (int)pt.y, (int)s_min_x, (int)s_max_x, (int)s_min_y, (int)s_max_y,
                          BSP_LCD_H_RES, BSP_LCD_V_RES);
}

// Touch log: where each touch started and ended, in screen pixels, so the mapping can be
// worked out from taps on the targets below without reading the screen.
static lv_point_t s_touch_start;

static void touch_pressed_cb(lv_event_t *e)
{
    (void)e;
    lv_indev_get_point(lv_indev_active(), &s_touch_start);
}

static void touch_released_cb(lv_event_t *e)
{
    (void)e;
    lv_point_t pt;
    lv_indev_get_point(lv_indev_active(), &pt);
    ESP_LOGI(TAG, "touch: down %d,%d  up %d,%d  seen x %d..%d y %d..%d", (int)s_touch_start.x,
             (int)s_touch_start.y, (int)pt.x, (int)pt.y, (int)s_min_x, (int)s_max_x, (int)s_min_y,
             (int)s_max_y);
}

// Crosshair targets, numbered left to right, row by row. Rows 1-3: a 3 x 3 grid at 1/4,
// 1/2 and 3/4 of the screen. Rows 4-6: the bottom band, where the controller's response
// flattens out (taps on the bottom buttons read the same raw y), at y 368, 400 and 432.
// Tap the centre of each.
static void build_targets(void)
{
    static const int gx[3] = {BSP_LCD_H_RES / 4, BSP_LCD_H_RES / 2, BSP_LCD_H_RES * 3 / 4};
    static const int gy[6] = {BSP_LCD_V_RES / 4, BSP_LCD_V_RES / 2, BSP_LCD_V_RES * 3 / 4, 368, 400, 432};
    for (int i = 0; i < 18; i++) {
        const int x = gx[i % 3], y = gy[i / 3];
        for (int k = 0; k < 2; k++) {
            lv_obj_t *bar = lv_obj_create(s_touch_overlay);
            lv_obj_remove_style_all(bar);
            lv_obj_set_style_bg_opa(bar, LV_OPA_COVER, 0);
            lv_obj_set_style_bg_color(bar, lv_color_hex(i < 9 ? 0x00e5ff : 0xffd54f), 0);
            lv_obj_set_size(bar, k ? 1 : 25, k ? 25 : 1);
            lv_obj_set_pos(bar, x - (k ? 0 : 12), y - (k ? 12 : 0));
            lv_obj_set_clickable(bar, false);
        }
        lv_obj_t *n = lv_label_create(s_touch_overlay);
        lv_obj_set_style_text_font(n, &lv_font_montserrat_14, 0);
        lv_obj_set_style_text_color(n, lv_color_hex(i < 9 ? 0x00e5ff : 0xffd54f), 0);
        lv_label_set_text_fmt(n, "%d", i + 1);
        lv_obj_set_pos(n, x + 6, y - 18);
        ESP_LOGI(TAG, "touch target %d at %d,%d", i + 1, x, y);
    }
}

static void build_touch(lv_obj_t *p)
{
    lv_obj_set_scrollable(p, false);
    s_touch_label = label(p, &lv_font_montserrat_20, "Tap yellow crosses 10-18, 3x each.\nThen draw along the edges.");
    lv_obj_align(s_touch_label, LV_ALIGN_TOP_LEFT, 0, 0);
    lv_obj_add_event_cb(p, touch_cb, LV_EVENT_PRESSING, NULL);
    lv_obj_add_event_cb(p, touch_pressed_cb, LV_EVENT_PRESSED, NULL);
    lv_obj_add_event_cb(p, touch_released_cb, LV_EVENT_RELEASED, NULL);

    bsp_touch_log_raw = true;  // raw controller coordinates on the serial log too
    s_touch_overlay = lv_obj_create(lv_layer_top());
    lv_obj_remove_style_all(s_touch_overlay);
    lv_obj_set_pos(s_touch_overlay, 0, 0);
    lv_obj_set_size(s_touch_overlay, BSP_LCD_H_RES, BSP_LCD_V_RES);
    lv_obj_set_clickable(s_touch_overlay, false);
    lv_obj_set_hidden(s_touch_overlay, true);
    build_targets();
}

// ---- Keys ---------------------------------------------------------------------------

static lv_obj_t *s_keys_state;
static int s_counts[BOARD_EV_PMIC_PKEY_LONG + 1];

static void keys_refresh(void)
{
    board_input_raw_t raw;
    board_input_raw(&raw);
    lv_label_set_text_fmt(s_keys_state,
                          "PWR  %s   BOOT  %s\n"
                          "PWR short %d  long %d\n"
                          "BOOT short %d  long %d\n"
                          "PMIC key short %d  long %d\n"
                          "EXIO 0x%02X  polls %" PRIu32 "  i2c err %" PRIu32,
                          raw.pwr ? "DOWN" : "up", raw.boot ? "DOWN" : "up", s_counts[BOARD_EV_PWR_SHORT],
                          s_counts[BOARD_EV_PWR_LONG], s_counts[BOARD_EV_BOOT_SHORT],
                          s_counts[BOARD_EV_BOOT_LONG], s_counts[BOARD_EV_PMIC_PKEY_SHORT],
                          s_counts[BOARD_EV_PMIC_PKEY_LONG], raw.exio, raw.polls, raw.i2c_errors);
}

static void build_keys(lv_obj_t *p)
{
    column(p);
    s_keys_state = label(p, &lv_font_montserrat_20, "");
    label(p, &lv_font_montserrat_14, "BOOT long = next page. Hold PWR 12 s: should power off at ~10 s.");
    s_keys_log = label(p, &lv_font_montserrat_14, "");
}

// ---- Power --------------------------------------------------------------------------

static lv_obj_t *s_power_state;

static const char *chg_state_name(int s)
{
    static const char *n[] = {"tri-charge", "pre-charge", "const current", "const voltage", "done", "stopped"};
    return (s >= 0 && s < 6) ? n[s] : "?";
}

static void power_refresh(void)
{
    board_pmic_status_t st;
    board_pmic_status(&st, true);
    if (!st.ok) {
        lv_label_set_text(s_power_state, "PMIC unavailable: charge state UNKNOWN");
        lv_obj_set_style_text_color(s_power_state, C_BAD, 0);
        return;
    }
    lv_label_set_text_fmt(s_power_state,
                          "Battery %s  %d %%  %d mV\n"
                          "VBUS %s  %d mV\n"
                          "System %d mV\n"
                          "Charger: %s (%s)\n"
                          "Set: %d mA, %d mV\nCharge config: %s",
                          st.battery ? "yes" : "NO", st.battery_pct, st.battery_mv, st.vbus ? "IN" : "out",
                          st.vbus_mv, st.sys_mv, st.charging ? "charging" : "not charging",
                          chg_state_name(st.charger_state), st.charge_ma_set, st.charge_mv_set,
                          st.charger_verified ? "VERIFIED" : "UNVERIFIED");
    lv_obj_set_style_text_color(s_power_state, st.charger_verified ? lv_color_white() : C_BAD, 0);
}

static void power_off_cb(lv_event_t *e)
{
    (void)e;
    log_event("power off requested");
    board_pmic_power_off();
}

static void build_power(lv_obj_t *p)
{
    column(p);
    s_power_state = label(p, &lv_font_montserrat_20, "");
    button(p, "Hold to power off", power_off_cb, LV_EVENT_LONG_PRESSED, NULL);
    s_power_log = label(p, &lv_font_montserrat_14, "");
}

// ---- Sound --------------------------------------------------------------------------

static void beep_cb(lv_event_t *e)
{
    const int vol = (int)(intptr_t)lv_event_get_user_data(e);
    const board_note_t n[] = {{880, 400, 0}};
    board_audio_play(n, 1, vol);
}

static void chime_cb(lv_event_t *e)
{
    (void)e;
    // E6 C6 G6: a placeholder three-note chime.
    const board_note_t n[] = {{1319, 260, 0}, {0, 60, 0}, {1047, 260, 0}, {0, 60, 0}, {1568, 700, 0}};
    board_audio_play(n, sizeof n / sizeof n[0], 70);
}

static void stop_cb(lv_event_t *e)
{
    (void)e;
    board_audio_stop();
}

static void build_sound(lv_obj_t *p)
{
    column(p);
    button(p, "Beep 30 %", beep_cb, LV_EVENT_CLICKED, (void *)30);
    button(p, "Beep 60 %", beep_cb, LV_EVENT_CLICKED, (void *)60);
    button(p, "Beep 100 %", beep_cb, LV_EVENT_CLICKED, (void *)100);
    button(p, "Chime", chime_cb, LV_EVENT_CLICKED, NULL);
    button(p, "Stop", stop_cb, LV_EVENT_CLICKED, NULL);
}

// ---- IMU ----------------------------------------------------------------------------

static lv_obj_t *s_imu_label, *s_imu_motion;
static float s_gx, s_gy, s_gz;  // low-pass gravity estimate
static int64_t s_motion_until;

static const char *orientation(float ax, float ay, float az)
{
    if (az > 0.8f) return "face UP";
    if (az < -0.8f) return "face DOWN";
    if (ay > 0.6f) return "upright";
    if (ay < -0.6f) return "upside down";
    if (ax > 0.6f || ax < -0.6f) return "on its side";
    return "tilted";
}

static void imu_refresh(void)
{
    float ax, ay, az;
    if (!board_imu_read(&ax, &ay, &az)) {
        lv_label_set_text(s_imu_label, "IMU read failed");
        return;
    }
    const float k = 0.1f;
    s_gx += k * (ax - s_gx);
    s_gy += k * (ay - s_gy);
    s_gz += k * (az - s_gz);
    const float dx = ax - s_gx, dy = ay - s_gy, dz = az - s_gz;
    const float jolt = sqrtf(dx * dx + dy * dy + dz * dz);
    const int64_t now = esp_timer_get_time() / 1000;
    if (jolt > 0.12f) s_motion_until = now + 700;

    // LVGL's built-in printf has no float support (CONFIG_LV_USE_FLOAT is off): %f there
    // desyncs the varargs and the %s reads a garbage pointer. Format with libc instead.
    char buf[96];
    snprintf(buf, sizeof buf, "x %+.2f g\ny %+.2f g\nz %+.2f g\n|a| %.2f g\n\n%s", ax, ay, az,
             sqrtf(ax * ax + ay * ay + az * az), orientation(ax, ay, az));
    lv_label_set_text(s_imu_label, buf);
    lv_label_set_text(s_imu_motion, now < s_motion_until ? "MOTION" : "still");

    // Once a second on the serial log too, so readings can be taken while the screen faces
    // down (or from the dock) without picking the puck up to look.
    static int64_t s_imu_logged;
    if (now - s_imu_logged >= 1000) {
        s_imu_logged = now;
        ESP_LOGI(TAG, "imu: x %+.3f y %+.3f z %+.3f |a| %.3f g  %s  %s", ax, ay, az,
                 sqrtf(ax * ax + ay * ay + az * az), orientation(ax, ay, az),
                 now < s_motion_until ? "MOTION" : "still");
    }
    lv_obj_set_style_text_color(s_imu_motion, now < s_motion_until ? C_OK : C_DIM, 0);
}

static lv_obj_t *s_imu_cal;

static void imu_cal_show(const char *status, lv_color_t color)
{
    float ox, oy, oz;
    const bool saved = board_imu_calibration(&ox, &oy, &oz);
    char buf[96];
    snprintf(buf, sizeof buf, "%s\noffsets %+.3f %+.3f %+.3f g%s", status, ox, oy, oz, saved ? "" : " (none)");
    lv_label_set_text(s_imu_cal, buf);
    lv_obj_set_style_text_color(s_imu_cal, color, 0);
}

// Runs one tick after the click so "keep still" is on screen during the ~1.6 s of sampling.
static void imu_cal_run(lv_timer_t *t)
{
    (void)t;
    const esp_err_t err = board_imu_calibrate_flat();
    s_gx = s_gy = 0.0f;  // restart the motion filter on the new zero
    s_gz = 1.0f;
    if (err == ESP_OK) {
        log_event("IMU calibrated");
        imu_cal_show("Calibrated", C_OK);
    } else if (err == ESP_ERR_INVALID_STATE) {
        imu_cal_show("Rejected: lay it flat, screen up, keep still", C_BAD);
    } else {
        imu_cal_show(esp_err_to_name(err), C_BAD);
    }
}

static void imu_cal_cb(lv_event_t *e)
{
    (void)e;
    imu_cal_show("Calibrating: keep still...", lv_color_white());
    lv_timer_set_repeat_count(lv_timer_create(imu_cal_run, 50, NULL), 1);
}

static void imu_cal_reset_cb(lv_event_t *e)
{
    (void)e;
    const esp_err_t err = board_imu_calibration_reset();
    if (err == ESP_OK) log_event("IMU calibration cleared");
    imu_cal_show(err == ESP_OK ? "Cleared: raw readings" : esp_err_to_name(err),
                 err == ESP_OK ? C_DIM : C_BAD);
}

static void build_imu(lv_obj_t *p)
{
    column(p);
    s_imu_label = label(p, &lv_font_montserrat_24, "");
    s_imu_motion = label(p, &lv_font_montserrat_48, "");

    lv_obj_t *row = lv_obj_create(p);
    lv_obj_remove_style_all(row);
    lv_obj_set_size(row, lv_pct(100), LV_SIZE_CONTENT);
    lv_obj_set_flex_flow(row, LV_FLEX_FLOW_ROW);
    lv_obj_set_style_pad_column(row, 10, 0);
    lv_obj_t *cal = button(row, "Calibrate flat", imu_cal_cb, LV_EVENT_CLICKED, NULL);
    lv_obj_set_flex_grow(cal, 2);
    lv_obj_t *reset = button(row, "Reset", imu_cal_reset_cb, LV_EVENT_CLICKED, NULL);
    lv_obj_set_flex_grow(reset, 1);

    s_imu_cal = label(p, &lv_font_montserrat_14, "");
    imu_cal_show("Calibrate: lay flat, screen up, tap", C_DIM);
}

// ---- RTC ----------------------------------------------------------------------------

static lv_obj_t *s_rtc_label;
static int64_t s_rtc_ref_s = -1, s_rtc_ref_us;

static void rtc_refresh(void)
{
    int64_t t;
    const bool valid = board_rtc_get(&t);
    if (s_rtc_ref_s < 0 && valid) {
        s_rtc_ref_s = t;
        s_rtc_ref_us = esp_timer_get_time();
    }
    const long drift = s_rtc_ref_s < 0 ? 0
                                       : (long)((t - s_rtc_ref_s) - (esp_timer_get_time() - s_rtc_ref_us) / 1000000);
    const int sod = (int)(((t % 86400) + 86400) % 86400);
    lv_label_set_text_fmt(s_rtc_label, "UTC %02d:%02d:%02d\nepoch %lld\n%s\nRTC vs CPU: %+ld s", sod / 3600,
                          (sod / 60) % 60, sod % 60, (long long)t, valid ? "time VALID" : "time LOST / never set",
                          drift);
    lv_obj_set_style_text_color(s_rtc_label, valid ? lv_color_white() : C_BAD, 0);
}

static void rtc_set_cb(lv_event_t *e)
{
    (void)e;
    // 2026-12-24 18:00:00 UTC. Real time comes from SNTP in the app.
    board_rtc_set(1798135200LL);
    s_rtc_ref_s = -1;
    log_event("RTC set to 2026-12-24 18:00 UTC");
}

static void build_rtc(lv_obj_t *p)
{
    column(p);
    s_rtc_label = label(p, &lv_font_montserrat_24, "");
    button(p, "Set 2026-12-24 18:00", rtc_set_cb, LV_EVENT_CLICKED, NULL);
    label(p, &lv_font_montserrat_14,
          "Set it, unplug USB and battery for a minute, reconnect: must say LOST. "
          "Set it, power off from the Pwr page, power on: must still be VALID and ticking.");
}

// ---- timers -------------------------------------------------------------------------

static void next_page(void)
{
    const uint32_t cur = lv_tabview_get_tab_active(s_tv);
    lv_tabview_set_active(s_tv, (cur + 1) % PG_COUNT, LV_ANIM_OFF);
}

static void events_timer_cb(lv_timer_t *t)
{
    (void)t;
    board_event_t ev;
    while (board_input_get(&ev, 0)) {
        if (ev.type <= BOARD_EV_PMIC_PKEY_LONG) s_counts[ev.type]++;
        log_event(board_event_name(ev.type));
        if (ev.type == BOARD_EV_BOOT_LONG) next_page();
        if (ev.type == BOARD_EV_PWR_SHORT) {
            const board_note_t n[] = {{1760, 60, 0}};
            board_audio_play(n, 1, 40);  // audible click confirms the press
        }
    }
    const uint32_t page = lv_tabview_get_tab_active(s_tv);
    lv_obj_set_hidden(s_touch_overlay, page != PG_TOUCH);
    if (page == PG_KEYS) keys_refresh();
    if (page == PG_IMU) imu_refresh();
}

static void slow_timer_cb(lv_timer_t *t)
{
    (void)t;
    const uint32_t page = lv_tabview_get_tab_active(s_tv);
    if (page == PG_POWER) power_refresh();
    if (page == PG_RTC) rtc_refresh();
}

void app_main(void)
{
    ESP_LOGI(TAG, "kitchen puck bring-up");
    esp_err_t board_err = board_init();
    if (board_err != ESP_OK) {
        ESP_LOGE(TAG, "board/display power initialization failed: %s", esp_err_to_name(board_err));
        return;
    }

    board_pmic_log_defaults();
    lv_display_t *disp = board_display_start();
    if (!disp) {
        ESP_LOGE(TAG, "display start failed");
        return;
    }
    if (board_input_start(50) != ESP_OK) ESP_LOGE(TAG, "physical key input unavailable");

    bsp_display_lock(0);
    lv_theme_default_init(disp, lv_color_hex(0x2196f3), lv_color_hex(0xffb300), true, &lv_font_montserrat_20);
    lv_obj_set_style_bg_color(lv_screen_active(), lv_color_black(), 0);

    s_tv = lv_tabview_create(lv_screen_active());
    lv_tabview_set_tab_bar_size(s_tv, 44);
    // No swipe between tabs: it would fight with drawing on the Touch page.
    lv_obj_set_scrollable(lv_tabview_get_content(s_tv), false);
    lv_obj_set_style_text_font(lv_tabview_get_tab_bar(s_tv), &lv_font_montserrat_14, 0);
    for (int i = 0; i < PG_COUNT; i++) s_page[i] = lv_tabview_add_tab(s_tv, k_tab_names[i]);

    build_info(s_page[PG_INFO]);
    build_lcd(s_page[PG_LCD]);
    build_touch(s_page[PG_TOUCH]);
    build_keys(s_page[PG_KEYS]);
    build_power(s_page[PG_POWER]);
    build_sound(s_page[PG_SOUND]);
    build_imu(s_page[PG_IMU]);
    build_rtc(s_page[PG_RTC]);
    build_frame();

    lv_timer_create(events_timer_cb, 50, NULL);
    lv_timer_create(slow_timer_cb, 1000, NULL);
    bsp_display_unlock();
}
