// Kitchen puck desktop simulator.
//
//   puck_sim [--puck N] [--zoom Z] [--fresh] [--state DIR]
//   puck_sim --headless [--run "cmd; cmd"] [--script FILE]
//
// Interactive keys: press H in the window, or see sim_print_help().

#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <unistd.h>

#include <SDL2/SDL.h>

#include "app.h"
#include "headless.h"
#include "lvgl.h"
#include "sim.h"

#define W 368
#define H 448

// SDL key presses are collected here and handled in the main loop, outside LVGL's
// event processing (a "reset" deletes and recreates the whole screen).
static char s_pending[16][16];
static int s_npending;

static int key_watch(void *user, SDL_Event *e)
{
    (void)user;
    if (e->type != SDL_KEYDOWN || e->key.repeat || s_npending >= 16) return 0;
    const char *name = NULL;
    switch (e->key.keysym.sym) {
    case SDLK_SPACE: name = "pwr"; break;
    case SDLK_l: name = "pwr_long"; break;
    case SDLK_b: name = "boot"; break;
    case SDLK_n: name = "boot_long"; break;
    case SDLK_d: name = "dock_toggle"; break;
    case SDLK_m: name = "motion"; break;
    case SDLK_f: name = "flip"; break;
    case SDLK_r: name = "rotate"; break;
    case SDLK_j: name = "jump"; break;
    case SDLK_x: name = "reset"; break;
    case SDLK_RIGHTBRACKET: name = "faster"; break;
    case SDLK_LEFTBRACKET: name = "slower"; break;
    case SDLK_0: name = "realtime"; break;
    case SDLK_p: name = "peer_toggle"; break;
    case SDLK_h: name = "help"; break;
    default: return 0;
    }
    snprintf(s_pending[s_npending++], sizeof s_pending[0], "%s", name);
    return 0;
}

static char *read_file(const char *path)
{
    FILE *f = fopen(path, "rb");
    if (!f) return NULL;
    fseek(f, 0, SEEK_END);
    const long n = ftell(f);
    fseek(f, 0, SEEK_SET);
    char *buf = n >= 0 ? malloc((size_t)n + 1) : NULL;
    const size_t got = buf ? fread(buf, 1, (size_t)n, f) : 0;
    if (buf) buf[got] = 0;
    fclose(f);
    return buf;
}

int main(int argc, char **argv)
{
    sim_options_t opt = {.puck_id = 1, .state_dir = "sim_state"};
    float zoom = 1.5f;
    const char *run = NULL, *script = NULL;

    for (int i = 1; i < argc; i++) {
        if (!strcmp(argv[i], "--puck") && i + 1 < argc) opt.puck_id = atoi(argv[++i]);
        else if (!strcmp(argv[i], "--zoom") && i + 1 < argc) zoom = (float)atof(argv[++i]);
        else if (!strcmp(argv[i], "--state") && i + 1 < argc) opt.state_dir = argv[++i];
        else if (!strcmp(argv[i], "--fresh")) opt.fresh = true;
        else if (!strcmp(argv[i], "--headless")) opt.headless = true;
        else if (!strcmp(argv[i], "--run") && i + 1 < argc) run = argv[++i];
        else if (!strcmp(argv[i], "--script") && i + 1 < argc) script = argv[++i];
        else {
            fprintf(stderr, "usage: %s [--puck N] [--zoom Z] [--fresh] [--state DIR] "
                            "[--headless [--run CMDS] [--script FILE]]\n", argv[0]);
            return 2;
        }
    }

    lv_init();
    lv_tick_set_cb(sim_lv_tick);

    if (opt.headless) {
        lv_display_t *disp = headless_display_create();
        sim_init(&opt, disp);
        app_init();
        char *text = script ? read_file(script) : NULL;
        if (script && !text) {
            fprintf(stderr, "cannot read %s\n", script);
            return 2;
        }
        const int rc = headless_run(text ? text : (run ? run : "wait 100"));
        free(text);
        return rc;
    }

    lv_display_t *disp = lv_sdl_window_create(W, H);
    lv_sdl_window_set_zoom(disp, zoom);
    lv_sdl_mouse_create();
    sim_init(&opt, disp);
    app_init();
    SDL_AddEventWatch(key_watch, NULL);
    sim_print_help();

    uint32_t last_title = 0;
    for (;;) {
        sim_update_realtime();
        for (int i = 0; i < s_npending; i++) {
            if (!strcmp(s_pending[i], "help")) sim_print_help();
            else sim_control(s_pending[i]);
        }
        s_npending = 0;

        const uint32_t sleep_ms = lv_timer_handler();
        if (sim_lv_tick() - last_title > 250) {
            char title[160];
            sim_status(title, sizeof title);
            lv_sdl_window_set_title(disp, title);
            last_title = sim_lv_tick();
        }
        usleep((sleep_ms > 10 ? 10 : sleep_ms) * 1000);
    }
}
