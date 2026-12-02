// Headless mode: no window. Virtual time, scripted input, screenshots to BMP.
//
// Script: commands separated by ';' or newlines, '#' starts a comment.
//   wait MS                 advance virtual time (LVGL and the app run in 5 ms steps)
//   tap X Y                 finger down 80 ms, up
//   hold X Y MS             finger down for MS
//   press X Y / release     finger down until "release" (for shots mid-gesture)
//   move X Y MS             while pressed: slide the finger to X Y over MS
//   drag X1 Y1 X2 Y2 MS     finger moves in a straight line
//   key NAME                any sim control: pwr, pwr_long, boot, dock, reset, ...
//   set S                   set the ready time to S seconds (as the drum or QUICK SET would)
//   keys NAME NAME          two controls in the same controller tick
//   expect_remaining LO HI  fail unless the time left (s) is within LO..HI
//   shot FILE.bmp           save the screen
//   expect STATE            fail (exit 1) unless the timer is in STATE (idle, running, ...)
//   expect_label TEXT       require a non-hidden label with this exact text on the active screen
//   expect_poweroffs N      fail unless hal_power_off() has been called N times so far
//   expect_brightness PCT   fail unless the screen was last set to this brightness
//   expect_missed 0|1       fail unless the "an alarm rang out unanswered" mark is clear / set
//   value                   print state, dial value and time left
//   chimewav N FILE.wav     chime N at gentle / urgent / full volume, for listening
//   echo TEXT

#include "headless.h"

#include <stdio.h>
#include <stdlib.h>
#include <string.h>

#include "app.h"
#include "kt/chime.h"
#include "lvgl.h"
#include "sim.h"

#define W 368
#define H 448

static uint16_t s_fb[W * H];
static bool s_pressed;
static int32_t s_tx, s_ty;
static int s_failures;
static bool s_skip_pixels;

// During unattended intervals keep the normal LVGL layout, tick and refresh
// cadence. Only the final framebuffer is observed, when a screenshot is taken.
static void headless_invalid_area(lv_event_t *e)
{
    if (s_skip_pixels) {
        lv_area_t *area = lv_event_get_param(e);
        *area = (lv_area_t){0, 0, 0, 0};
    }
}

static void flush_cb(lv_display_t *d, const lv_area_t *a, uint8_t *px)
{
    (void)a;
    (void)px;  // direct mode: LVGL draws straight into s_fb
    lv_display_flush_ready(d);
}

static void touch_read(lv_indev_t *indev, lv_indev_data_t *data)
{
    (void)indev;
    data->point.x = s_tx;
    data->point.y = s_ty;
    data->state = s_pressed ? LV_INDEV_STATE_PRESSED : LV_INDEV_STATE_RELEASED;
}

lv_display_t *headless_display_create(void)
{
    lv_display_t *d = lv_display_create(W, H);
    lv_display_set_color_format(d, LV_COLOR_FORMAT_RGB565);
    lv_display_set_buffers(d, s_fb, NULL, sizeof s_fb, LV_DISPLAY_RENDER_MODE_DIRECT);
    lv_display_set_flush_cb(d, flush_cb);
    lv_display_add_event_cb(d, headless_invalid_area, LV_EVENT_INVALIDATE_AREA, NULL);
    lv_indev_t *t = lv_indev_create();
    lv_indev_set_type(t, LV_INDEV_TYPE_POINTER);
    lv_indev_set_read_cb(t, touch_read);
    return d;
}

static void run_ms(int64_t ms)
{
    for (int64_t t = 0; t < ms; t += 5) {
        sim_advance_ms(5);
        lv_timer_handler();
    }
}

static bool write_bmp(const char *path)
{
    lv_refr_now(NULL);
    FILE *f = fopen(path, "wb");
    if (!f) return false;
    const uint32_t row = W * 3, size = 54 + row * H;
    uint8_t hdr[54] = {'B', 'M'};
    hdr[2] = (uint8_t)size, hdr[3] = (uint8_t)(size >> 8), hdr[4] = (uint8_t)(size >> 16);
    hdr[10] = 54, hdr[14] = 40;
    hdr[18] = (uint8_t)W, hdr[19] = (uint8_t)(W >> 8);
    const int32_t neg_h = -H;  // top-down rows
    memcpy(&hdr[22], &neg_h, 4);
    hdr[26] = 1, hdr[28] = 24;
    fwrite(hdr, 1, sizeof hdr, f);
    uint8_t line[W * 3];
    for (int y = 0; y < H; y++) {
        for (int x = 0; x < W; x++) {
            const uint16_t p = s_fb[y * W + x];
            const uint8_t r = (uint8_t)((p >> 11) << 3), g = (uint8_t)(((p >> 5) & 0x3F) << 2), b = (uint8_t)((p & 0x1F) << 3);
            line[x * 3] = b, line[x * 3 + 1] = g, line[x * 3 + 2] = r;
        }
        fwrite(line, 1, sizeof line, f);
    }
    fclose(f);
    return true;
}

// Escalation preview: the pattern at the alarm's gentle, urgent and full volumes.
static bool write_chime_wav(int index, const char *path)
{
    const kt_chime_t *c = kt_chime((unsigned)index);
    static const int volumes[3] = {35, 75, 100};
    enum { SR = 16000, MAX = SR * 12 };
    static int16_t pcm[MAX];
    size_t n = 0;
    static kt_synth_t synth;
    for (int r = 0; r < 3; r++) {
        kt_synth_start(&synth, c->notes, c->count, SR, volumes[r]);
        n += kt_synth_render(&synth, pcm + n, MAX - n);
        for (int k = 0; k < SR / 2 && n < MAX; k++) pcm[n++] = 0;  // 0.5 s gap
    }
    FILE *f = fopen(path, "wb");
    if (!f) return false;
    const uint32_t data = (uint32_t)(n * 2), riff = 36 + data, sr = SR, byterate = SR * 2;
    const uint16_t pcm_fmt = 1, ch = 1, align = 2, bits = 16;
    const uint32_t fmt_len = 16;
    fwrite("RIFF", 1, 4, f), fwrite(&riff, 4, 1, f), fwrite("WAVEfmt ", 1, 8, f);
    fwrite(&fmt_len, 4, 1, f), fwrite(&pcm_fmt, 2, 1, f), fwrite(&ch, 2, 1, f);
    fwrite(&sr, 4, 1, f), fwrite(&byterate, 4, 1, f), fwrite(&align, 2, 1, f), fwrite(&bits, 2, 1, f);
    fwrite("data", 1, 4, f), fwrite(&data, 4, 1, f), fwrite(pcm, 2, n, f);
    fclose(f);
    return true;
}

static bool has_label(lv_obj_t *obj, const char *text)
{
    if (lv_obj_is_hidden(obj)) return false;
    if (lv_obj_has_class(obj, &lv_label_class) && !strcmp(lv_label_get_text(obj), text)) return true;
    const uint32_t count = lv_obj_get_child_count(obj);
    for (uint32_t i = 0; i < count; i++) {
        if (has_label(lv_obj_get_child(obj, (int32_t)i), text)) return true;
    }
    return false;
}

static void exec(char *cmd)
{
    char *hash = strchr(cmd, '#');
    if (hash) *hash = 0;
    char op[32] = "";
    if (sscanf(cmd, "%31s", op) != 1) return;
    const char *rest = cmd + strspn(cmd, " \t");
    rest += strlen(op);
    rest += strspn(rest, " \t");

    int a, b, c, d, e;
    char s[256];
    if (!strcmp(op, "wait") && sscanf(rest, "%d", &a) == 1) {
        run_ms(a);
    } else if (!strcmp(op, "advance") && sscanf(rest, "%d", &a) == 1) {
        s_skip_pixels = true;
        run_ms(a);
        s_skip_pixels = false;
        lv_obj_invalidate(lv_screen_active());
    } else if (!strcmp(op, "stall") && sscanf(rest, "%d", &a) == 1 && a >= 0) {
        sim_advance_ms(a);  // hardware time passes while the controller cannot run
    } else if (!strcmp(op, "queue") && sscanf(rest, "%255s", s) == 1) {
        if (!sim_control(s)) s_failures++;
    } else if (!strcmp(op, "expect_chime") && sscanf(rest, "%d", &a) == 1) {
        if (sim_last_chime() != a) {
            printf("FAIL expected chime %d, last %d\n", a, sim_last_chime());
            s_failures++;
        }
    } else if (!strcmp(op, "expect_setting")) {
        bool found = false;
        for (int i = 0; i < APP_SET_COUNT; i++) {
            snprintf(s, sizeof s, "%s=%s", app_setting_label(i), app_setting_value(i));
            if (!strcmp(s, rest)) found = true;
        }
        if (!found) {
            printf("FAIL expected setting %s\n", rest);
            s_failures++;
        }
    } else if (!strcmp(op, "tap") && sscanf(rest, "%d %d", &a, &b) == 2) {
        s_tx = a, s_ty = b, s_pressed = true;
        run_ms(80);
        s_pressed = false;
        run_ms(80);
    } else if (!strcmp(op, "hold") && sscanf(rest, "%d %d %d", &a, &b, &c) == 3) {
        s_tx = a, s_ty = b, s_pressed = true;
        run_ms(c);
        s_pressed = false;
        run_ms(80);
    } else if (!strcmp(op, "press") && sscanf(rest, "%d %d", &a, &b) == 2) {
        s_tx = a, s_ty = b, s_pressed = true;  // stays down until "release" (shots mid-hold)
    } else if (!strcmp(op, "move") && sscanf(rest, "%d %d %d", &a, &b, &c) == 3) {
        const int x0 = s_tx, y0 = s_ty, steps = c / 10 > 0 ? c / 10 : 1;  // finger stays down
        for (int i = 1; i <= steps; i++) {
            s_tx = x0 + (a - x0) * i / steps;
            s_ty = y0 + (b - y0) * i / steps;
            run_ms(10);
        }
    } else if (!strcmp(op, "release")) {
        s_pressed = false;
        run_ms(80);
    } else if (!strcmp(op, "drag") && sscanf(rest, "%d %d %d %d %d", &a, &b, &c, &d, &e) == 5) {
        s_pressed = true;
        const int steps = e / 10 > 0 ? e / 10 : 1;
        for (int i = 0; i <= steps; i++) {
            s_tx = a + (c - a) * i / steps;
            s_ty = b + (d - b) * i / steps;
            run_ms(10);
        }
        s_pressed = false;
        run_ms(80);
    } else if (!strcmp(op, "set") && sscanf(rest, "%d", &a) == 1 && a > 0) {
        // The ready time, as the drum or a QUICK SET tile would leave it (any length).
        const kt_state_t st = app_timer()->state;
        if (st == KT_STATE_IDLE || st == KT_STATE_DISMISSED) app_send(KT_EV_EDIT, 0);
        app_send(KT_EV_SET_DURATION, a);
        run_ms(60);
    } else if (!strcmp(op, "key") && sscanf(rest, "%255s", s) == 1) {
        if (!sim_control(s)) {
            printf("unknown key '%s'\n", s);
            s_failures++;
        }
        run_ms(60);
    } else if (!strcmp(op, "keys") && sscanf(rest, "%127s %127s", s, s + 128) == 2) {
        if (!sim_control(s) || !sim_control(s + 128)) {
            printf("unknown key in '%s'\n", rest);
            s_failures++;
        }
        run_ms(60);
    } else if (!strcmp(op, "expect_remaining") && sscanf(rest, "%d %d", &a, &b) == 2) {
        const int left = (int)(kt_timer_remaining_ms(app_timer(), hal_now_ms()) / 1000);
        if (left < a || left > b) {
            printf("FAIL expect %d..%d s left, got %d\n", a, b, left);
            s_failures++;
        } else {
            printf("ok   %d s left\n", left);
        }
    } else if (!strcmp(op, "shot") && sscanf(rest, "%255s", s) == 1) {
        if (write_bmp(s)) printf("shot %s\n", s);
        else {
            printf("cannot write %s\n", s);
            s_failures++;
        }
    } else if (!strcmp(op, "expect_label") || !strcmp(op, "expect_no_label")) {
        if (has_label(lv_screen_active(), rest) != !strcmp(op, "expect_label")) {
            printf("FAIL label visibility for '%s'\n", rest);
            s_failures++;
        } else {
            printf("ok   label '%s'\n", rest);
        }
    } else if (!strcmp(op, "expect") && sscanf(rest, "%255s", s) == 1) {
        const char *now = kt_state_name(app_timer()->state);
        if (strcmp(now, s) != 0) {
            printf("FAIL expect %s, got %s\n", s, now);
            s_failures++;
        } else {
            printf("ok   %s\n", s);
        }
    } else if (!strcmp(op, "expect_announces_min") && sscanf(rest, "%d", &a) == 1) {
        if (sim_announce_count() < a) {
            printf("FAIL expect >= %d announces, got %d\n", a, sim_announce_count());
            s_failures++;
        } else {
            printf("ok   %d announces\n", sim_announce_count());
        }
    } else if (!strcmp(op, "expect_brightness") && sscanf(rest, "%d", &a) == 1) {
        if (sim_brightness() != a) {
            printf("FAIL expect brightness %d %%, got %d %%\n", a, sim_brightness());
            s_failures++;
        } else {
            printf("ok   brightness %d %%\n", a);
        }
    } else if (!strcmp(op, "expect_poweroffs") && sscanf(rest, "%d", &a) == 1) {
        if (sim_power_off_count() != a) {
            printf("FAIL expect %d power-offs, got %d\n", a, sim_power_off_count());
            s_failures++;
        } else {
            printf("ok   %d power-offs\n", a);
        }
    } else if (!strcmp(op, "expect_missed") && sscanf(rest, "%d", &a) == 1) {
        const int missed = app_timer()->missed_ms != 0;
        if (missed != (a != 0)) {
            printf("FAIL expect missed=%d, got %d\n", a != 0, missed);
            s_failures++;
        } else {
            printf("ok   missed=%d\n", missed);
        }
    } else if (!strcmp(op, "chimewav") && sscanf(rest, "%d %255s", &a, s) == 2) {
        if (write_chime_wav(a, s)) printf("wav %s (%s)\n", s, kt_chime((unsigned)a)->name);
        else {
            printf("cannot write %s\n", s);
            s_failures++;
        }
    } else if (!strcmp(op, "value")) {
        const kt_timer_t *t = app_timer();
        printf("value %s set=%ds remaining=%ds\n", kt_state_name(t->state), (int)t->set_s,
               (int)(kt_timer_remaining_ms(t, hal_now_ms()) / 1000));
    } else if (!strcmp(op, "echo")) {
        printf("%s\n", rest);
    } else {
        printf("bad command: %s\n", cmd);
        s_failures++;
    }
}

int headless_run(const char *script)
{
    char *copy = strdup(script);
    for (char *save = NULL, *line = strtok_r(copy, "\n", &save); line; line = strtok_r(NULL, "\n", &save)) {
        char *hash = strchr(line, '#');  // comments may contain ';'
        if (hash) *hash = 0;
        for (char *s2 = NULL, *cmd = strtok_r(line, ";", &s2); cmd; cmd = strtok_r(NULL, ";", &s2)) exec(cmd);
    }
    free(copy);
    char status[160];
    sim_status(status, sizeof status);
    printf("%s\n%s\n", status, s_failures ? "SCRIPT FAILED" : "script ok");
    return s_failures ? 1 : 0;
}
