/*
 * Space Karting — flying kart races through a futuristic canyon, on the e3d engine.
 *
 * Up to four karts fly three laps of a canyon: you against up to three computer drivers. Fly
 * through the colour hoops for a boost, through the crystal pods for bonuses, past laser gates
 * (fly between the beams), through tunnels with blast doors, over updraft vents and under arches.
 *
 * Bonuses (up to three held): SEEKER (a homing pulse at the kart ahead), EMP MINE (stalls the
 * engine of whoever flies into it), AEGIS (a shield that stops one hit), ION BOOST, MAGNET (pulls
 * you to the kart ahead and holds it back), FLARES (three bolts in a fan), GRAV WELL (a vortex that
 * drags karts in) and PHASE (pass through everything for 3 s).
 *
 * Controls: the stick (or D-pad) steers, up climbs (Pitch: inverted in the menu swaps it);
 * A = gas (or R2), L2 = air brake (analog L2 too); B, X or Y = use the bonus picked (every top face button:
 * pads label them differently), L2 (air brake) + B = use it backwards
 * (mines and wells: lob them ahead); L1 / R1 = pick a bonus; START / SELECT = pause.
 * Touch: drag in the view to steer (gas on while the finger is down); the right bar's USE button,
 * the left bar picks the next bonus, the top-right corner pauses.
 *
 * Records: /sd/data/spacekarting/records.txt (best lap and best 3-lap race per track),
 * settings in settings.txt there (the pause menu's MODE = standard / high fps is quality=0/1,
 * DITHER is dither=0/1). High FPS also draws 330 m ahead instead of 440 m (the LOD switch follows).
 *
 * Modules: see sk.h. The race is a fixed 120 Hz step (sim.c); ESP-NOW multiplayer: net.h.
 *
 * Arguments: `auto` = the computer flies your kart too (no records), `fps` = show the frame rate,
 *            `secs N` = exit after N s, `track N`, `laps N`, `rivals N` (0..3), `level N` (0..2),
 *            `driver N`, `race` = straight into a race, `icon` = a still for the icon,
 *            `nosound`, `keys` = log the buttons pressed, `log` = log the race's events,
 *            `hifps` = start in High FPS mode, `dither` = dithering on,
 *            `host N` = open a multiplayer lobby, start when N players are in, `join` = join the
 *            first lobby heard (with `auto` the computer flies every player: a test without hands).
 *
 * Multiplayer (net.h): MULTIPLAYER in the title's menu (HOST RACE / JOIN RACE), on boards with ESP-NOW.
 */
#include "sk.h"
#include "e3d_sprite.h"
#include "logo_space.h"     /* the title logo */
#include "logo_karting.h"
#include "net.h"
#include "../common/gmenu.h"

#include <stdio.h>
#include <stdlib.h>
#include <sys/stat.h>

PAPP_MANIFEST(.id = "giltal.spacekarting", .name = "Space Karting", .version = PAPP_APP_VERSION, .main_stack = 16384);

/* ── Settings and records ────────────────────────────────────────────────── */
#define DATA_DIR "/sd/data/spacekarting"
#define REC_PATH DATA_DIR "/records.txt"
#define SET_PATH DATA_DIR "/settings.txt"
#define REC_LAPS 3

static int  g_track, g_driver, g_rivals = 3, g_laps = 3, g_level = 1;
static bool g_invert, g_show_fps;
static int  g_quality;                      /* 0 = standard, 1 = high fps (E3D_QUALITY_FAST) */
static bool g_dither;                       /* ordered dithering of smooth shading */
static bool g_auto, g_icon, g_keys, g_race_now, g_evlog;
static float g_best_lap[8], g_best_race[8];   /* per track, 0 = none */

static void settings_io(bool save)
{
    if (save) {
        mkdir("/sd/data", 0777);
        mkdir(DATA_DIR, 0777);
        FILE *f = fopen(SET_PATH, "w");
        if (f) {
            fprintf(f, "track=%d\ndriver=%d\nrivals=%d\nlaps=%d\nlevel=%d\ninvert=%d\nsound=%d\nfps=%d\nquality=%d\ndither=%d\n",
                    g_track, g_driver, g_rivals, g_laps, g_level, g_invert ? 1 : 0, g_sound_on ? 1 : 0, g_show_fps ? 1 : 0,
                    g_quality, g_dither ? 1 : 0);
            fclose(f);
        }
        return;
    }
    FILE *f = fopen(SET_PATH, "r");
    if (!f)
        return;
    char line[64];
    while (fgets(line, sizeof(line), f)) {
        char key[24];
        int v;
        if (sscanf(line, "%23[a-z]=%d", key, &v) != 2)
            continue;
        if (!strcmp(key, "track"))
            g_track = v >= 0 && v < k_ntracks ? v : 0;
        else if (!strcmp(key, "driver"))
            g_driver = v & 3;
        else if (!strcmp(key, "rivals"))
            g_rivals = v >= 0 && v <= 3 ? v : 3;
        else if (!strcmp(key, "laps"))
            g_laps = v >= 1 && v <= 5 ? v : 3;
        else if (!strcmp(key, "level"))
            g_level = v >= 0 && v <= 2 ? v : 1;
        else if (!strcmp(key, "invert"))
            g_invert = v != 0;
        else if (!strcmp(key, "sound"))
            g_sound_on = v != 0;
        else if (!strcmp(key, "fps"))
            g_show_fps = v != 0;
        else if (!strcmp(key, "quality"))
            g_quality = v ? 1 : 0;
        else if (!strcmp(key, "dither"))
            g_dither = v != 0;
    }
    fclose(f);
}

static void records_io(bool save)
{
    if (save) {
        mkdir("/sd/data", 0777);
        mkdir(DATA_DIR, 0777);
        FILE *f = fopen(REC_PATH, "w");
        if (f) {
            fprintf(f, "SPACEKARTING 1\n");
            for (int t = 0; t < k_ntracks; t++)
                fprintf(f, "track %d lap %d race %d\n", t, (int)(g_best_lap[t] * 100.f + 0.5f), (int)(g_best_race[t] * 100.f + 0.5f));
            fclose(f);
        }
        return;
    }
    FILE *f = fopen(REC_PATH, "r");
    if (!f)
        return;
    char line[80];
    while (fgets(line, sizeof(line), f)) {
        int t, l, r;
        if (sscanf(line, "track %d lap %d race %d", &t, &l, &r) == 3 && t >= 0 && t < k_ntracks && l >= 0 && r >= 0) {
            g_best_lap[t] = (float)l / 100.f;
            g_best_race[t] = (float)r / 100.f;
        }
    }
    fclose(f);
}

/* ── States ──────────────────────────────────────────────────────────────── */
enum { ST_TITLE, ST_RACE, ST_LOBBY };
static int   g_state;
static int   g_human = -1, g_view;
static float g_t, g_state_t, g_done_t, g_view_t;
static bool  g_new_lap_rec, g_new_race_rec;
static bool  g_mp, g_net_ok;                      /* a race with other consoles; ESP-NOW there */
static int   g_host_need, g_lob_sel;              /* `host N`; the lobby picked in the join list */
static bool  g_join_auto;
static float g_lob_t;
static hud_t g_hud;
static e3d_t *g_e;

static void note(const char *s, uint16_t col, float secs)
{
    snprintf(g_hud.msg, sizeof(g_hud.msg), "%s", s);
    g_hud.msg_col = col;
    g_hud.msg_t = secs;
}

static void set_levels(void)
{
    for (int i = 0; i < g_w.nk; i++)
        g_w.k[i].ai_lvl = (i == g_human) ? 2 : g_level;
}

/* the title's demo: four computer karts, the camera hopping between them */
static void start_demo(void)
{
    sim_reset(g_track, 4, 99, -1, -1, (uint32_t)papp_time_us() | 1u);
    g_human = -1;
    for (int i = 0; i < g_w.nk; i++)
        g_w.k[i].ai_lvl = 2;
    ai_reset();
    g_view = 0;
    g_view_t = 0;
    render_cam_reset(g_view);
    g_state = ST_TITLE;
    g_state_t = 0;
}

static bool switch_track(int t);

static void start_race(void)
{
    if (g_track != g_w.track || g_tr.npod == 0)
        switch_track(g_track);
    uint32_t seed = (uint32_t)papp_time_us() | 1u;
    papp_random(&seed, sizeof(seed));
    int nk = 1 + g_rivals;
    g_human = nk - 1;
    sim_reset(g_track, nk, g_laps, g_human, g_driver, seed | 1u);
    set_levels();
    ai_reset();
    g_view = g_human;
    render_cam_reset(g_view);
    g_state = ST_RACE;
    g_state_t = 0;
    g_done_t = 0;
    g_new_lap_rec = g_new_race_rec = false;
    g_hud.msg_t = 0;
    papp_log("spacekarting: race on %s, %d laps, %d karts, level %d, seed %08lx\n", g_trk->name, g_laps, nk, g_level,
             (unsigned long)seed);
}

/* ── Multiplayer ─────────────────────────────────────────────────────────── */
static void start_race_mp(const net_start_t *st)
{
    if (st->track != g_w.track || g_tr.npod == 0) {
        g_track = st->track % k_ntracks;
        switch_track(g_track);
    }
    unsigned humans = 0;
    for (int i = 0; i < st->nk; i++)
        if (st->owner[i])
            humans |= 1u << i;
    sim_reset_slots(st->track, st->nk, st->laps, st->kind, humans, st->seed);
    g_human = net_my_slot();
    for (int i = 0; i < g_w.nk; i++)
        g_w.k[i].ai_lvl = (humans >> i) & 1u ? 2 : st->level;
    ai_reset();
    g_mp = true;
    g_view = g_human;
    render_cam_reset(g_view);
    g_state = ST_RACE;
    g_state_t = 0;
    g_done_t = 0;
    g_new_lap_rec = g_new_race_rec = false;
    g_hud.msg_t = 0;
    papp_log("spacekarting: multiplayer race %d on %s, %d laps, %d karts, slot %d (%s)\n", st->race_no,
             k_tracks[st->track % k_ntracks].name, st->laps, st->nk, g_human, net_role() == NR_RACE_HOST ? "host" : "client");
}

static void host_start(void)
{
    net_start_t st;
    net_host_start(&st);
    start_race_mp(&st);
}

static void lobby_open(bool host)
{
    if (!net_open()) {
        note("NO ESP-NOW", 0xF800, 2.f);
        return;
    }
    if (host)
        net_host_begin(g_track, g_laps, g_level, g_rivals, g_driver);
    else
        net_search_begin(g_driver);
    g_lob_sel = 0;
    g_lob_t = 0;
    g_state = ST_LOBBY;
    g_state_t = 0;
}

static void lobby_leave(void)
{
    net_close();
    g_mp = false;
    start_demo();
}

/* ── Input ───────────────────────────────────────────────────────────────── */
#define PAUSE_H 26
#define USE_Y   190
typedef struct {
    kart_input_t k;
    bool pause, start, tap, back, up, down;
} input_t;
static uint32_t s_prev_btn;
static int   s_touch_n;
static bool  s_use_touch, s_next_touch;

static float stick_curve(int raw)
{
    const float dz = 0.12f;
    float v = clampf((float)raw / 30000.f, -1.f, 1.f), m = fabsf(v);
    if (m <= dz)
        return 0;
    float u = (m - dz) / (1.f - dz);
    u = u * (0.35f + 0.65f * u);
    return v < 0 ? -u : u;
}

static input_t read_input(papp_surface_t *surf)
{
    input_t a = { 0 };
    papp_gamepad_t pad = { 0 };
    uint32_t held = papp_input_gamepad(0, &pad) ? pad.buttons : 0;
    uint32_t press = held & ~s_prev_btn;
    s_prev_btn = held;
    if (g_keys && press)
        papp_log("spacekarting: pressed %08lx, held %08lx\n", (unsigned long)press, (unsigned long)held);
    float sx = 0, sy = 0;
    if (held & PAPP_BTN_LEFT)
        sx -= 1.f;
    if (held & PAPP_BTN_RIGHT)
        sx += 1.f;
    if (held & PAPP_BTN_UP)
        sy += 1.f;
    if (held & PAPP_BTN_DOWN)
        sy -= 1.f;
    if (sx == 0 && (pad.lx > 3500 || pad.lx < -3500))
        sx = stick_curve(pad.lx);
    if (sy == 0 && (pad.ly > 3500 || pad.ly < -3500))
        sy = -stick_curve(pad.ly);
    float gas = (held & (PAPP_BTN_A | PAPP_BTN_R2)) ? 1.f : 0.f;
    if (pad.rt > 3000)
        gas = fmaxf(gas, (float)pad.rt / 65535.f);
    bool brake = (held & PAPP_BTN_L2) || pad.lt > 20000;
    uint8_t btn = 0;
    if (press & (PAPP_BTN_B | PAPP_BTN_X | PAPP_BTN_Y))
        btn |= KI_USE;
    if (brake)
        btn |= KI_BACK;                 /* use while braking = backwards */
    if (press & PAPP_BTN_R1)
        btn |= KI_NEXT;
    if (press & PAPP_BTN_L1)
        btn |= KI_PREV;
    if (press & PAPP_BTN_A)
        a.start = true;
    a.back = (press & PAPP_BTN_B) != 0;
    a.up = (press & PAPP_BTN_UP) != 0;
    a.down = (press & PAPP_BTN_DOWN) != 0;
    if (press & (PAPP_BTN_START | PAPP_BTN_SELECT))
        a.pause = true;

    /* touch: a stick in the view, USE and the pause corner on the right, the left bar = next bonus */
    papp_touch_point_t tp[3];
    int n = papp_disp_touch(surf, tp, 3);
    bool steer = false, use_t = false, next_t = false;
    for (int i = 0; i < n && i < 3; i++) {
        int x = tp[i].x, y = tp[i].y;
        if (x >= VR && y < PAUSE_H + 6) {
            if (s_touch_n == 0)
                a.pause = true;
        } else if (g_state != ST_RACE) {
            if (s_touch_n == 0)
                a.tap = true;
        } else if (x >= VR - 4 && y >= USE_Y - 4) {
            use_t = true;
        } else if (x < VX + 2) {
            next_t = true;
        } else if (x >= VX && !steer) {
            if (!g_hud.steer_on) {
                g_hud.ax = x;
                g_hud.ay = y;
            }
            g_hud.fx = x;
            g_hud.fy = y;
            steer = true;
        }
    }
    if (use_t && !s_use_touch)
        btn |= KI_USE;
    if (next_t && !s_next_touch)
        btn |= KI_NEXT;
    s_use_touch = use_t;
    s_next_touch = next_t;
    g_hud.use_on = use_t || (held & (PAPP_BTN_B | PAPP_BTN_X | PAPP_BTN_Y));
    g_hud.steer_on = steer;
    if (steer) {
        sx = clampf((float)(g_hud.fx - g_hud.ax) / 45.f, -1.f, 1.f);
        sy = clampf(-(float)(g_hud.fy - g_hud.ay) / 40.f, -1.f, 1.f);
        gas = 1.f;
    }
    s_touch_n = n > 0 ? n : 0;
    if (g_invert)
        sy = -sy;
    a.k.steer = (int8_t)(clampf(sx, -1, 1) * 127.f);
    a.k.climb = (int8_t)(clampf(sy, -1, 1) * 127.f);
    a.k.thr = (uint8_t)(clampf(gas, 0, 1) * 255.f);
    a.k.btn = btn | (gas >= 0.99f ? KI_GAS : 0) | (brake ? KI_BRAKE : 0);
    return a;
}

/* ── Events: sounds, messages, rumble ────────────────────────────────────── */
static float kart_dist(int i)
{
    const kart_t *a = &g_w.k[i], *b = &g_w.k[g_view];
    float dx = wrapx(a->x - b->x), dz = a->z - b->z;
    return sqrtf(dx * dx + dz * dz);
}

static void rumble(uint16_t strong, uint16_t weak, uint32_t ms)
{
    if (g_human >= 0 && g_view == g_human)
        papp_input_rumble(0, strong, weak, ms);
}

static void events(void)
{
    char b[40];
    for (int n = 0; n < g_w.nev; n++) {
        const event_t *e = &g_w.ev[n];
        if (g_evlog && e->type != EV_WALL && e->type != EV_PASS && e->type != EV_BUMP)
            papp_log("spacekarting: t %.2f event %d kart %d (%s) a %d b %d\n", (double)g_w.race_t, e->type, e->kart,
                     k_drivers[g_w.k[e->kart].kind].name, e->a, e->b);
        bool me = e->kart == g_view;
        bool near = kart_dist(e->kart) < 120.f;
        switch (e->type) {
        case EV_BEEP:
            if (g_state == ST_RACE)
                sfx(440.f, 440.f, 160, WAVE_SQUARE, 0.14f);
            break;
        case EV_GO:
            if (g_state == ST_RACE)
                sfx(880.f, 880.f, 380, WAVE_SQUARE, 0.16f);
            break;
        case EV_PICK:
            if (me) {
                sfx(660.f, 1320.f, 110, WAVE_TRI, 0.16f);
                sfx_at(990.f, 1760.f, 120, WAVE_TRI, 0.12f, 90);
                note(k_items[e->a].name, k_items[e->a].col, 1.2f);
            }
            break;
        case EV_USE:
            if (!near)
                break;
            switch (e->a) {
            case IT_SEEKER: sfx(300.f, 1400.f, 260, WAVE_TRI, 0.16f); break;
            case IT_FLARES:
                for (int k = 0; k < 3; k++)
                    sfx_at(900.f, 300.f, 90, WAVE_SQUARE, 0.10f, k * 60);
                break;
            case IT_MINE:
            case IT_WELL: sfx(200.f, 90.f, 260, WAVE_TRI, 0.18f); break;
            case IT_SHIELD: sfx(400.f, 800.f, 300, WAVE_TRI, 0.14f); break;
            case IT_BOOST: sfx(200.f, 900.f, 500, WAVE_NOISE, 0.18f); break;
            case IT_MAGNET: sfx(160.f, 320.f, 400, WAVE_SQUARE, 0.09f); break;
            case IT_PHASE: sfx(1200.f, 300.f, 500, WAVE_TRI, 0.12f); break;
            }
            break;
        case EV_HIT:
            if (me) {
                sfx(200.f, 40.f, 600, WAVE_BOOM, 0.5f);
                rumble(50000, 30000, 350);
                note(e->b == 255 ? "ZAPPED" : "HIT", 0xF800, 1.2f);
            } else if (e->a == g_view) {
                snprintf(b, sizeof(b), "HIT %s", k_drivers[g_w.k[e->kart].kind].name);
                note(b, 0x07E0, 1.2f);
                sfx(500.f, 1000.f, 150, WAVE_SQUARE, 0.12f);
            } else if (near)
                sfx(180.f, 50.f, 300, WAVE_BOOM, 0.25f);
            break;
        case EV_BLOCK:
            if (me) {
                note("BLOCKED", 0x4C9F, 1.f);
                sfx(1200.f, 600.f, 200, WAVE_TRI, 0.16f);
            }
            break;
        case EV_STALL:
            if (me) {
                note("EMP", 0xFD20, 1.f);
                sfx(800.f, 60.f, 700, WAVE_SQUARE, 0.14f);
                rumble(30000, 20000, 500);
            }
            break;
        case EV_RING:
            if (me) {
                sfx(500.f, 1100.f, 180, WAVE_TRI, 0.14f);
                rumble(0, 15000, 120);
            }
            break;
        case EV_WALL:
            if (me) {
                sfx(140.f, 90.f, 150, WAVE_NOISE, 0.20f);
                rumble(20000, 0, 120);
            }
            break;
        case EV_BUMP:
            if (e->kart == g_view || e->a == g_view) {
                sfx(120.f, 60.f, 160, WAVE_BOOM, 0.3f);
                rumble(30000, 10000, 150);
            }
            break;
        case EV_LASER:
            if (me || near)
                sfx(2000.f, 400.f, 200, WAVE_SQUARE, me ? 0.14f : 0.06f);
            break;
        case EV_DOOR:
            if (me) {
                sfx(90.f, 40.f, 400, WAVE_BOOM, 0.4f);
                rumble(60000, 30000, 300);
                note("DOOR", 0xFD20, 1.f);
            }
            break;
        case EV_WELL:
            if (me)
                sfx(120.f, 300.f, 500, WAVE_TRI, 0.12f);
            break;
        case EV_LAP:
            if (me && g_state == ST_RACE) {
                if (e->a == g_w.laps - 1)
                    note("FINAL LAP", 0xFFE0, 2.f);
                else {
                    snprintf(b, sizeof(b), "LAP %d", e->a + 1);
                    note(b, 0xFFFF, 1.5f);
                }
                sfx(660.f, 660.f, 120, WAVE_TRI, 0.16f);
                sfx_at(880.f, 880.f, 200, WAVE_TRI, 0.16f, 130);
            }
            break;
        case EV_FINISH:
            if (me && g_state == ST_RACE) {
                snprintf(b, sizeof(b), "FINISHED %s", place_name(e->a));
                note(b, e->a == 1 ? 0xFEA0 : 0xFFFF, 4.f);
                static const float mel[4] = { 523.f, 659.f, 784.f, 1047.f };
                for (int k = 0; k < 4; k++)
                    sfx_at(mel[k], mel[k], 180, WAVE_TRI, 0.18f, k * 150);
            }
            break;
        case EV_PASS:
            if (me && g_state == ST_RACE && e->a < e->b)
                sfx(700.f, 900.f, 80, WAVE_TRI, 0.08f);
            break;
        }
    }
    g_w.nev = 0;
}

/* records when the human crosses the line */
static void check_records(void)
{
    if (g_human < 0 || g_auto)
        return;
    const kart_t *k = &g_w.k[g_human];
    bool save = false;
    int t = g_w.track;
    if (k->best_lap > 0 && (g_best_lap[t] <= 0 || k->best_lap < g_best_lap[t]) && !g_new_lap_rec) {
        if (k->done || k->lap >= 1) {
            g_best_lap[t] = k->best_lap;
            g_new_lap_rec = true;
            save = true;
        }
    }
    if (k->done && g_w.laps == REC_LAPS && (g_best_race[t] <= 0 || k->finish_t < g_best_race[t]) && !g_new_race_rec) {
        g_best_race[t] = k->finish_t;
        g_new_race_rec = true;
        save = true;
    }
    if (save)
        records_io(true);
}

/* the title logo: a sprite made by tools/make_logo.py and tools/make_sprite.py, centred where
 * the title text of that scale would be; false if it cannot be used (then draw the text) */
static bool title_logo(uint16_t *px, int stride, int w, int h, int y, int scale, const uint8_t *blob, size_t n)
{
    e3d_sprite s;
    if (!e3d_sprite_from_blob(&s, blob, n) || s.w > w)
        return false;
    e3d_sprite_draw(px, stride, w, h, (w - s.w) / 2, y - (s.h - 7 * scale) / 2, &s);
    return true;
}

/* ── Drawing over the 3D view ────────────────────────────────────────────── */
static void draw_title(uint16_t *px)
{
    char line[64], t1[16], t2[16];
    fill(px, 0, 0, VX - 1, H, 0x1083);
    fill(px, VR + 1, 0, W - VR - 1, H, 0x1083);
    shade_box(px, VX, 30, VR, 200, 4);
    if (!title_logo(px, W, W, H, 38, 5, logo_space, sizeof logo_space))
        text_c(px, 38, "SPACE", 0x07FF, 5);
    if (!title_logo(px, W, W, H, 74, 5, logo_karting, sizeof logo_karting))
        text_c(px, 74, "KARTING", 0xFE60, 5);
    text_c(px, 112, "FLYING KART RACES THROUGH THE CANYON", 0xFFFF, 1);
    text_c(px, 126, "STICK STEERS AND CLIMBS   A GAS   X BRAKE", 0xC618, 1);
    text_c(px, 136, "B/X/Y BONUS  L2 BRAKE  L2+B BACK  L1 R1 PICK", 0xC618, 1);
    text_c(px, 146, "HOOPS BOOST   PODS GIVE BONUSES", 0x9CF3, 1);
    fmt_time(t1, sizeof(t1), g_best_lap[g_track]);
    fmt_time(t2, sizeof(t2), g_best_race[g_track]);
    snprintf(line, sizeof(line), "%s   LAP %s   RACE %s", g_trk->name, g_best_lap[g_track] > 0 ? t1 : "-",
             g_best_race[g_track] > 0 ? t2 : "-");
    text_c(px, 162, line, 0x9FFF, 1);
    if (((int)(g_t * 2.f)) & 1)
        text_c(px, 182, "PRESS A OR TAP", 0xFFFF, 1);
}

static void draw_results(uint16_t *px)
{
    char line[64], tb[16];
    shade_box(px, VX + 20, 70, VR - 20, 100 + 14 * g_w.nk + 30, 3);
    text_c(px, 76, "RESULTS", 0xFFFF, 2);
    int order[MAX_KARTS];
    for (int i = 0; i < g_w.nk; i++)
        order[g_w.k[i].place - 1] = i;
    for (int r = 0; r < g_w.nk; r++) {
        const kart_t *k = &g_w.k[order[r]];
        if (k->done)
            fmt_time(tb, sizeof(tb), k->finish_t);
        else
            snprintf(tb, sizeof(tb), "--");
        snprintf(line, sizeof(line), "%s  %-9s %s", place_name(r + 1), k_drivers[k->kind].name, tb);
        int y = 100 + 14 * r;
        text_at(px, VX + 52, y, line, order[r] == g_human ? 0xFFE0 : 0xC618, 1);
        fill(px, VX + 38, y, 8, 8, rgb565(k_drivers[k->kind].body));
    }
    int y = 104 + 14 * g_w.nk;
    if (g_new_race_rec && ((int)(g_t * 3.f) & 1))
        text_c(px, y, "NEW RACE RECORD", 0x07E0, 1);
    else if (g_new_lap_rec && ((int)(g_t * 3.f) & 1))
        text_c(px, y, "NEW LAP RECORD", 0x07E0, 1);
    if (g_done_t > 2.f)
        text_c(px, y + 12, "PRESS A OR TAP", 0xBDF7, 1);
}

static void lobby_row(uint16_t *px, int y, const net_player_t *p, bool me, bool host)
{
    char line[48];
    snprintf(line, sizeof(line), "%-9s %s%s", k_drivers[p->kind & 3].name, me ? "YOU" : "PLAYER", host ? " (HOST)" : "");
    fill(px, VX + 46, y, 8, 8, rgb565(k_drivers[p->kind & 3].body));
    text_at(px, VX + 60, y, line, me ? 0xFFE0 : 0xFFFF, 1);
}

static void draw_lobby(uint16_t *px)
{
    char line[64];
    fill(px, 0, 0, VX - 1, H, 0x1083);
    fill(px, VR + 1, 0, W - VR - 1, H, 0x1083);
    shade_box(px, VX + 10, 22, VR - 10, 218, 4);
    int role = net_role();
    bool blink = ((int)(g_t * 2.f)) & 1;
    if (role == NR_HOST || role == NR_RACE_HOST) {
        text_c(px, 30, "HOSTING A RACE", 0x07FF, 2);
        snprintf(line, sizeof(line), "%s   %d LAPS   %s", k_tracks[g_track].name, g_laps, g_level == 0 ? "EASY" : g_level == 1 ? "NORMAL" : "HARD");
        text_c(px, 54, line, 0x9FFF, 1);
        net_player_t pl[4];
        int n = net_host_players(pl);
        for (int i = 0; i < n; i++)
            lobby_row(px, 74 + 14 * i, &pl[i], i == 0, i == 0);
        int ai = g_rivals < MAX_KARTS - n ? g_rivals : MAX_KARTS - n;
        snprintf(line, sizeof(line), "+ %d COMPUTER DRIVER%s   LEFT RIGHT", ai, ai == 1 ? "" : "S");
        text_c(px, 74 + 14 * 4 + 4, line, 0xC618, 1);
        text_c(px, 168, n > 1 ? "A START THE RACE" : blink ? "WAITING FOR PLAYERS..." : "", n > 1 ? 0x07E0 : 0xFFFF, 1);
        if (n == 1)
            text_c(px, 180, "A RACE ALONE", 0x8410, 1);
    } else if (role == NR_SEARCH) {
        text_c(px, 30, "JOIN A RACE", 0x07FF, 2);
        net_lobby_t lb[NET_MAX_HOSTS];
        int n = net_found(lb, NET_MAX_HOSTS);
        if (g_lob_sel >= n)
            g_lob_sel = n > 0 ? n - 1 : 0;
        if (n == 0)
            text_c(px, 90, blink ? "LOOKING FOR RACES..." : "", 0xFFFF, 1);
        for (int i = 0; i < n; i++) {
            snprintf(line, sizeof(line), "%s %-9s %s  %d LAPS  %d/4%s", i == g_lob_sel ? ">" : " ",
                     k_drivers[lb[i].pl[0].kind & 3].name, k_tracks[lb[i].track % k_ntracks].name, lb[i].laps, lb[i].np,
                     lb[i].racing ? "  RACING" : "");
            text_at(px, VX + 24, 62 + 16 * i, line, i == g_lob_sel ? 0xFFE0 : 0xC618, 1);
        }
        text_c(px, 168, n ? "UP DOWN PICK   A JOIN" : "", 0x07E0, 1);
    } else if (role == NR_JOINED) {
        const net_lobby_t *l = net_joined();
        text_c(px, 30, "JOINED", 0x07FF, 2);
        if (!l)
            text_c(px, 90, blink ? "ASKING THE HOST..." : "", 0xFFFF, 1);
        else {
            snprintf(line, sizeof(line), "%s   %d LAPS", k_tracks[l->track % k_ntracks].name, l->laps);
            text_c(px, 54, line, 0x9FFF, 1);
            for (int i = 0; i < l->np; i++)
                lobby_row(px, 74 + 14 * i, &l->pl[i], l->pl[i].id == net_my_id(), i == 0);
            text_c(px, 168, blink ? "WAITING FOR THE HOST TO START" : "", 0xFFFF, 1);
        }
    }
    snprintf(line, sizeof(line), "B BACK   ESP-NOW %s", net_status());
    text_c(px, 200, line, 0x8410, 1);
}

/* ── Presenting: a thread scales one frame with the PPA while the next is drawn ── */
static papp_surface_t *g_surf;
static papp_sem_t *g_pres_go, *g_pres_done;
static const uint16_t *volatile g_pres_buf;

static int presenter_main(void *arg)
{
    (void)arg;
    for (;;) {
        if (!papp_sem_take(g_pres_go, 100))
            continue;
        const uint16_t *buf = g_pres_buf;
        if (!buf)
            break;
        papp_disp_present_ext(g_surf, buf);
        papp_sem_give(g_pres_done);
    }
    return 0;
}

static void gm_click(int k)
{
    float f = k == 2 ? 880.f : k == 1 ? 660.f : 520.f;
    sfx(f, f, 35, WAVE_SQUARE, 0.07f);
}

static int menu_rows(const char *title, gm_row_t *rows, int n)
{
    papp_sem_take(g_pres_done, PAPP_WAIT_FOREVER);
    audio_engine(0, 0, 0);
    gm_ctx_t c = { g_surf, W, H, g_pres_buf, gm_click };
    int r = gm_menu(&c, title, rows, n, 0);
    papp_sem_give(g_pres_done);
    papp_input_flush();
    s_prev_btn = ~0u;
    s_touch_n = 3;
    return r;
}

static bool switch_track(int t)
{
    papp_log("spacekarting: building %s\n", k_tracks[t].name);
    int64_t t0 = papp_time_us();
    trk_free();
    bool ok = b_init() && trk_build(t);
    b_free();
    if (!ok)
        return false;
    ai_build_line();
    render_track_look(g_e);
    g_w.track = t;
    papp_log("spacekarting: %s built in %d ms (%d tunnels, %d hoops, %d pods, %d lasers, %d doors)\n", g_trk->name,
             (int)((papp_time_us() - t0) / 1000), g_tr.ntun, g_tr.nring, g_tr.npod, g_tr.nlaser, g_tr.ndoor);
    return true;
}

static const char *const k_onoff[] = { "OFF", "ON" };
static const char *const k_pitch[] = { "NORMAL", "INVERTED" };
static const char *const k_modes[] = { "STANDARD", "HIGH FPS" };

/* MODE and DITHER; high fps also shortens the view (the LOD switch follows it) */
static void apply_quality(e3d_t *e)
{
    e3d_set_quality(e, g_quality ? E3D_QUALITY_FAST : E3D_QUALITY_STANDARD);
    e3d_params_get(e)->dither = g_dither;
    g_view_d = g_quality ? 330.f : 440.f;
}

/* the title's menu: returns 1 = race, 0 = back, -1 = exit the game */
static int setup_menu(void)
{
    static const char *tracks[8], *drivers[MAX_KARTS];
    static const char *const rivals[] = { "0", "1", "2", "3" }, *const laps[] = { "1", "2", "3", "4", "5" },
                             *const level[] = { "EASY", "NORMAL", "HARD" };
    for (int i = 0; i < k_ntracks && i < 8; i++)
        tracks[i] = k_tracks[i].name;
    for (int i = 0; i < MAX_KARTS; i++)
        drivers[i] = k_drivers[i].name;
    int tr = g_track, dr = g_driver, rv = g_rivals, lp = g_laps - 1, lv = g_level, inv = g_invert;
    enum { M_RACE, M_TRACK, M_DRIVER, M_RIVALS, M_LAPS, M_LEVEL, M_PITCH, M_MULTI, M_EXIT };
    gm_row_t rows[] = { GM_ACT("RACE"), GM_OPT("TRACK", tracks, k_ntracks, &tr), GM_OPT("DRIVER", drivers, MAX_KARTS, &dr),
                        GM_OPT("RIVALS", rivals, 4, &rv), GM_OPT("LAPS", laps, 5, &lp), GM_OPT("LEVEL", level, 3, &lv),
                        GM_OPT("PITCH", k_pitch, 2, &inv), GM_ACT("MULTIPLAYER"), GM_ACT("EXIT") };
    /* without ESP-NOW the multiplayer row is left out (EXIT moves up) */
    if (!g_net_ok)
        rows[M_MULTI] = rows[M_EXIT];
    int r = menu_rows("SPACE KARTING", rows, g_net_ok ? 9 : 8);
    if (!g_net_ok && r == M_MULTI)
        r = M_EXIT;
    int multi = 0;
    if (r == M_MULTI) {
        /* the race settings above are the host's; the driver is each player's own */
        gm_row_t mrows[] = { GM_ACT("HOST RACE"), GM_ACT("JOIN RACE"), GM_ACT("BACK") };
        int m = menu_rows("MULTIPLAYER", mrows, 3);
        multi = m == 0 ? 2 : m == 1 ? 3 : 0;
    }
    bool changed = tr != g_track || dr != g_driver || rv != g_rivals || lp + 1 != g_laps || lv != g_level || inv != g_invert;
    g_driver = dr;
    g_rivals = rv;
    g_laps = lp + 1;
    g_level = lv;
    g_invert = inv;
    if (tr != g_track) {
        g_track = tr;
        if (!switch_track(g_track))
            return -1;
        start_demo();
    }
    if (changed)
        settings_io(true);
    if (r == M_EXIT)
        return -1;
    if (multi)
        return multi;
    return r == M_RACE ? 1 : 0;
}

/* returns false to exit */
static bool pause_menu(void)
{
    enum { M_RESUME, M_RESTART, M_SOUND, M_FPS, M_PITCH, M_MODE, M_DITHER, M_QUIT, M_EXIT };
    int snd = g_sound_on, fps = g_show_fps, inv = g_invert, q = g_quality, di = g_dither;
    gm_row_t rows[] = { GM_ACT("RESUME"), GM_ACT("RESTART RACE"), GM_OPT("SOUND", k_onoff, 2, &snd),
                        GM_OPT("SHOW FPS", k_onoff, 2, &fps), GM_OPT("PITCH", k_pitch, 2, &inv),
                        GM_OPT("MODE", k_modes, 2, &q), GM_OPT("DITHER", k_onoff, 2, &di), GM_ACT("QUIT RACE"),
                        GM_ACT("EXIT") };
    int r = menu_rows("PAUSED", rows, 9);
    if (snd != g_sound_on || fps != g_show_fps || inv != g_invert || q != g_quality || di != g_dither) {
        g_sound_on = snd;
        g_show_fps = fps;
        g_invert = inv;
        if (q != g_quality || di != g_dither) {
            g_quality = q;
            g_dither = di;
            apply_quality(g_e);
        }
        settings_io(true);
    }
    if (g_mp) {
        if (r == M_RESTART && net_role() == NR_RACE_HOST) {
            net_back_to_lobby();
            host_start();
        } else if (r == M_QUIT || r == M_EXIT)
            lobby_leave();
    } else if (r == M_RESTART)
        start_race();
    else if (r == M_QUIT)
        start_demo();
    return r != M_EXIT && !papp_exit_requested();
}

/* the engine of the kart in view */
static void engine_sound(void)
{
    const kart_t *k = &g_w.k[g_view];
    float spd = clampf(k->v / V_TOP, 0, 1.7f);
    bool on = k->stall_t <= 0;
    audio_engine(on ? 140.f + 360.f * spd + (k->boost_t > 0 ? 160.f : 0.f) : 70.f,
                 on ? 0.07f + 0.08f * spd : 0.02f, (g_state == ST_RACE ? 0.05f + 0.12f * spd : 0.03f) +
                 (k->boost_t > 0 ? 0.12f : 0.f));
}

int main(int argc, char **argv)
{
    settings_io(false);
    records_io(false);
    int secs = 0;
    bool nosound = false;
    for (int i = 1; i < argc; i++) {
        const char *a = argv[i];
        bool more = i + 1 < argc;
        if (!strcmp(a, "auto"))
            g_auto = g_race_now = true;
        else if (!strcmp(a, "fps"))
            g_show_fps = true;
        else if (!strcmp(a, "icon"))
            g_icon = true;
        else if (!strcmp(a, "log"))
            g_evlog = true;
        else if (!strcmp(a, "keys"))
            g_keys = true;
        else if (!strcmp(a, "nosound"))
            nosound = true;
        else if (!strcmp(a, "race"))
            g_race_now = true;
        else if (!strcmp(a, "secs") && more)
            secs = atoi(argv[++i]);
        else if (!strcmp(a, "track") && more)
            g_track = abs(atoi(argv[++i])) % k_ntracks;
        else if (!strcmp(a, "laps") && more)
            g_laps = (int)clampf((float)atoi(argv[++i]), 1, 9);
        else if (!strcmp(a, "rivals") && more)
            g_rivals = (int)clampf((float)atoi(argv[++i]), 0, 3);
        else if (!strcmp(a, "level") && more)
            g_level = (int)clampf((float)atoi(argv[++i]), 0, 2);
        else if (!strcmp(a, "driver") && more)
            g_driver = atoi(argv[++i]) & 3;
        else if (!strcmp(a, "host") && more)
            g_host_need = (int)clampf((float)atoi(argv[++i]), 1, 4);
        else if (!strcmp(a, "join"))
            g_join_auto = true;
        else if (!strcmp(a, "hifps"))
            g_quality = 1;
        else if (!strcmp(a, "dither"))
            g_dither = true;
    }
    srand((unsigned)papp_time_us());
    g_hud.show_fps = g_show_fps;

    papp_surface_cfg_t cfg = { .width = W, .height = H, .format = PAPP_PIXFMT_RGB565, .scale = PAPP_SCALE_FIT_ASPECT,
                               .buffers = 1 };
    g_surf = papp_disp_surface_create(&cfg);
    uint16_t *fb[2];
    for (int i = 0; i < 2; i++)
        fb[i] = papp_alloc(sizeof(uint16_t) * W * H, PAPP_MEM_LARGE | PAPP_MEM_DMA, 64);
    g_pres_go = papp_sem_create(0, 1);
    g_pres_done = papp_sem_create(1, 1);
    papp_thread_cfg_t pcfg = { .name = "sk_present", .stack_size = 4096, .prio = PAPP_PRIO_HIGH, .core = 0 };
    papp_thread_t *pres = (g_surf && fb[0] && fb[1] && g_pres_go && g_pres_done) ? papp_thread_create(presenter_main, NULL, &pcfg) : NULL;
    e3d_t *e = e3d_create(VW, H, 2);
    g_e = e;
    bool ok = pres && e;
    if (ok) {
        render_setup(e);
        apply_quality(e);
        ok = b_init() && kart_make_meshes() && items_make_meshes();
        b_free();
        ok = ok && switch_track(g_track);
    }
    if (!ok) {
        papp_log("spacekarting: out of memory\n");
        if (pres) {
            g_pres_buf = NULL;
            papp_sem_give(g_pres_go);
            papp_thread_join(pres, PAPP_WAIT_FOREVER, NULL);
        }
        trk_free();
        kart_free_meshes();
        items_free_meshes();
        if (e)
            e3d_destroy(e);
        return 1;
    }
    if (!nosound)
        audio_start();
    g_net_ok = net_present();
    papp_log("spacekarting: running%s, espnow %s\n", g_auto ? " (auto)" : "", g_net_ok ? "there" : "not there");

    start_demo();
    if (g_host_need > 0 || g_join_auto)
        lobby_open(g_host_need > 0);
    else if (g_race_now || g_icon)
        start_race();
    if (g_icon) {
        /* a still: the player's kart through the first hoops, two rivals ahead */
        g_w.state = RS_RACE;
        g_w.race_t = 20.f;
        const ring_t *r = &g_tr.ring[1];
        for (int i = 0; i < g_w.nk; i++) {
            kart_t *k = &g_w.k[i];
            float x = r->x - (i == g_human ? -2.5f : 30.f + 9.f * (float)i);
            k->x = k->px = x;
            k->y = k->py = r->y + (i == g_human ? 0.f : 2.f * (float)i - 2.f);
            k->z = k->pz = trk_z(x, r->lat + (i == g_human ? 0.f : 4.f * (float)i - 6.f));
            k->h = k->ph = trk_dir(x) + (i == g_human ? -0.12f : 0.f);
            k->roll = k->proll = i == g_human ? 0.35f : 0.f;
            k->v = V_TOP;
            k->boost_t = i == g_human ? 1.f : 0.f;
        }
        render_cam_reset(g_view);
    }

    int cur = 0, frames = 0;
    int64_t start = papp_time_us(), last = start, stat_t = last, log_t = last, seg_t = last;
    float fps = 0, acc = 0;
    bool run = true;
    int pf_n = 0, pf_max = 0, races = 0;
    double pf_t = 0, pf_geom = 0, pf_rast = 0, pf_upd = 0, pf_scene = 0, pf_e3d = 0, pf_hud = 0;
    float pf_worst = 999.f;
    int64_t frame_max_us = 0;
    while (run && !papp_exit_requested()) {
        int64_t now = papp_time_us();
        float dt = (float)(now - last) * 1e-6f, dt_raw = dt;
        last = now;
        if (dt > 0.1f)
            dt = 0.1f;
        if (secs > 0 && now - start > (int64_t)secs * 1000000)
            break;
        g_t += dt;
        g_state_t += dt;
        if (g_hud.msg_t > 0)
            g_hud.msg_t -= dt;

        input_t in = read_input(g_surf);
        if (in.pause) {
            if (g_state == ST_TITLE) {
                int r = setup_menu();
                if (r < 0)
                    run = false;
                else if (r >= 2)
                    lobby_open(r == 2);
                else if (r > 0)
                    start_race();
            } else if (g_state == ST_LOBBY)
                lobby_leave();
            else
                run = pause_menu();
            last = papp_time_us();
            continue;
        }
        if (g_state == ST_TITLE && (in.start || in.tap) && g_state_t > 0.3f) {
            int r = setup_menu();
            if (r < 0)
                run = false;
            else if (r >= 2)
                lobby_open(r == 2);
            else if (r > 0)
                start_race();
            last = papp_time_us();
            continue;
        }

        /* multiplayer: the lobby, a race starting, the host's world */
        if (net_role() != NR_OFF) {
            net_poll();
            net_start_t st;
            if (net_start_received(&st)) {
                start_race_mp(&st);
                acc = 0;
            }
            int role = net_role();
            if (g_state == ST_LOBBY) {
                g_lob_t += dt;
                if (in.back && g_state_t > 0.3f) {
                    if (role == NR_JOINED)
                        net_search_begin(g_driver);
                    else
                        lobby_leave();
                } else if (role == NR_HOST) {
                    net_player_t pl[4];
                    int n = net_host_players(pl);
                    if ((in.start && g_state_t > 0.3f) || (g_host_need > 0 && n >= g_host_need && g_lob_t > 2.f)) {
                        host_start();
                        acc = 0;
                    }
                    if (in.k.steer != 0 && g_state_t > 0.2f) {
                        static float rep_t;
                        rep_t -= dt;
                        if (rep_t <= 0) {
                            g_rivals = (g_rivals + (in.k.steer > 0 ? 1 : 3)) % 4;
                            net_host_begin(g_track, g_laps, g_level, g_rivals, g_driver);
                            rep_t = 0.25f;
                        }
                    }
                } else if (role == NR_SEARCH) {
                    net_lobby_t lb[NET_MAX_HOSTS];
                    int n = net_found(lb, NET_MAX_HOSTS);
                    if (in.up && g_lob_sel > 0)
                        g_lob_sel--;
                    if (in.down && g_lob_sel < n - 1)
                        g_lob_sel++;
                    if (n > 0 && ((in.start && g_state_t > 0.3f) || (g_join_auto && g_lob_t > 1.f)))
                        net_join(lb[g_lob_sel < n ? g_lob_sel : 0].host);
                }
            } else if (g_state == ST_RACE && g_mp) {
                if (role == NR_JOINED || role == NR_SEARCH) {
                    /* the host went back to its lobby (or left) */
                    g_mp = false;
                    start_demo();
                    g_state = ST_LOBBY;
                    g_state_t = 0;
                    if (role == NR_SEARCH)
                        note("THE HOST LEFT", 0xF800, 3.f);
                } else if (!net_client_sync() && role == NR_RACE_CLIENT) {
                    lobby_leave();
                    note("HOST LOST", 0xF800, 3.f);
                }
            }
        }
        bool human_done = g_human >= 0 && g_w.k[g_human].done;
        if (g_state == ST_RACE && human_done) {
            if (g_done_t == 0)
                races++;
            g_done_t += dt;
            if ((in.start || in.tap) && g_done_t > 2.f) {
                if (g_mp) {
                    net_back_to_lobby();
                    g_mp = false;
                    start_demo();
                    g_state = ST_LOBBY;
                    g_state_t = 0;
                } else
                    start_demo();
                last = papp_time_us();
                continue;
            }
            if (g_auto && g_done_t > 6.f) {
                if (!g_mp)
                    start_race();
                else if (net_role() == NR_RACE_HOST) {
                    net_back_to_lobby();
                    host_start();
                    acc = 0;
                }
            }
        }

        /* the fixed steps */
        if (!g_icon) {
            acc += dt;
            bool mp = g_mp && g_state == ST_RACE;
            if (mp && net_role() == NR_RACE_CLIENT) {
                acc += net_clock_adjust();
                if (net_waiting()) {
                    acc = 0;                     /* no word from the host: hold */
                    if (g_hud.msg_t < 0.2f)
                        note("WAITING FOR THE HOST", 0xFFE0, 0.5f);
                }
            }
            int n = 0;
            while (acc >= TICK_DT && n < 12) {
                kart_input_t ki[MAX_KARTS];
                if (mp) {
                    kart_input_t mine = in.k;
                    if (g_auto && g_human >= 0)
                        ai_think(g_human, &mine);
                    else if (n > 0)
                        mine.btn &= (uint8_t)~(KI_USE | KI_NEXT | KI_PREV);
                    net_step_inputs(ki, &mine);
                } else
                    for (int i = 0; i < g_w.nk; i++) {
                        if (i == g_human && !g_auto && !g_w.k[i].done) {
                            ki[i] = in.k;
                            if (n > 0)
                                ki[i].btn &= (uint8_t)~(KI_USE | KI_NEXT | KI_PREV);
                        } else
                            ai_think(i, &ki[i]);
                    }
                sim_step(ki);
                acc -= TICK_DT;
                n++;
            }
            if (n >= 12)
                acc = mp ? fminf(acc, 0.3f) : 0;     /* multiplayer: catch up over the next frames */
            events();
            check_records();
        }
        float alpha = clampf(acc / TICK_DT, 0, 1);
        if (g_state == ST_TITLE || g_state == ST_LOBBY) {
            g_view_t += dt;
            if (g_view_t > 9.f) {
                g_view = (g_view + 1) % g_w.nk;
                g_view_t = 0;
                render_cam_reset(g_view);
            }
        }
        render_cam_follow(g_view, dt);
        engine_sound();

        uint16_t *px = fb[cur];
        int64_t t1 = papp_time_us();
        e3d_begin(e, px + VX, W);
        render_scene(e, g_view, alpha, g_icon);
        int64_t t2 = papp_time_us();
        e3d_end(e);
        int64_t t3 = papp_time_us();
        g_hud.view = g_view;
        g_hud.t = g_t;
        g_hud.fps = fps;
        g_hud.show_fps = g_show_fps;
        if (g_icon) {
            fill(px, 0, 0, VX, H, 0);
            fill(px, VR, 0, W - VR, H, 0);
        } else if (g_state == ST_TITLE)
            draw_title(px);
        else if (g_state == ST_LOBBY) {
            draw_lobby(px);
            if (g_hud.msg_t > 0)
                text_c(px, 8, g_hud.msg, g_hud.msg_col, 1);
        }
        else {
            hud_race(px, &g_hud);
            if (human_done && g_done_t > 1.5f)
                draw_results(px);
        }
        int64_t t4 = papp_time_us();
        if (t4 - now > frame_max_us)
            frame_max_us = t4 - now;
        if (t4 - now > 60000)
            papp_log("spacekarting: slow frame %d ms: update %d, scene %d, e3d %d, hud %d ms\n", (int)((t4 - now) / 1000),
                     (int)((t1 - now) / 1000), (int)((t2 - t1) / 1000), (int)((t3 - t2) / 1000), (int)((t4 - t3) / 1000));

        frames++;
        if (now - stat_t >= 1000000) {
            fps = (float)frames * 1e6f / (float)(now - stat_t);
            frames = 0;
            stat_t = now;
            if (g_state == ST_RACE && g_w.state == RS_RACE && pf_n > 30)
                pf_worst = fminf(pf_worst, fps);
        }
        bool racing = g_state == ST_RACE && g_w.state == RS_RACE && !human_done;
        if (racing) {
            if (pf_n == 0)
                seg_t = now;
            const e3d_stats *st = e3d_get_stats(e);
            pf_n++;
            pf_t += dt_raw;
            pf_geom += st->t_geom_us;
            pf_rast += st->t_raster_us;
            pf_upd += (double)(t1 - now);
            pf_scene += (double)(t2 - t1);
            pf_e3d += (double)(t3 - t2);
            pf_hud += (double)(t4 - t3);
            if (st->t_geom_us + st->t_raster_us > pf_max && pf_n > 10)
                pf_max = st->t_geom_us + st->t_raster_us;
        }
        if (pf_n > 100 && (!racing || now - seg_t >= 30000000)) {
            if (pf_worst > 998.f)
                pf_worst = (float)(pf_n / pf_t);
            papp_log("spacekarting: perf race %d%s: %.1f fps average, worst 1 s %.1f, geom %.1f ms + raster %.1f ms, worst "
                     "frame %.1f ms; update %.2f, scene %.2f, e3d %.2f, hud %.2f ms\n", races, racing ? " (30 s)" : "",
                     pf_n / pf_t, (double)pf_worst, pf_geom / pf_n / 1000.0, pf_rast / pf_n / 1000.0, pf_max / 1000.0,
                     pf_upd / pf_n / 1000.0, pf_scene / pf_n / 1000.0, pf_e3d / pf_n / 1000.0, pf_hud / pf_n / 1000.0);
            pf_n = 0;
            pf_t = pf_geom = pf_rast = pf_upd = pf_scene = pf_e3d = pf_hud = 0;
            pf_worst = 999.f;
            pf_max = 0;
        } else if (!racing)
            pf_n = 0;
        if (now - log_t >= 5000000) {
            const e3d_stats *st = e3d_get_stats(e);
            const kart_t *k = &g_w.k[g_view];
            papp_log("spacekarting: %.1f fps, state %d/%d, t %.1f, view %d lap %d place %d x %.0f y %.1f v %.0f, held %d, "
                     "objs %d, tris %d/%d, geom %d us, raster %d us, slowest frame %d ms\n", (double)fps, g_state, g_w.state,
                     (double)g_w.race_t, g_view, k->lap, k->place, (double)k->x, (double)k->y, (double)k->v, k->nheld,
                     st->objects, st->tris_drawn, st->tris_in, st->t_geom_us, st->t_raster_us, (int)(frame_max_us / 1000));
            /* the karts one by one only with "log": a few lines every 5 s are enough to follow a race */
            if (g_state == ST_RACE && g_evlog)
                for (int i = 0; i < g_w.nk; i++)
                    papp_log("spacekarting:   kart %d %-8s place %d lap %d prog %.0f v %.0f %s\n", i,
                             k_drivers[g_w.k[i].kind].name, g_w.k[i].place, g_w.k[i].lap, (double)g_w.k[i].prog,
                             (double)g_w.k[i].v, g_w.k[i].done ? "done" : "");
            net_log_stats();
            frame_max_us = 0;
            log_t = now;
        }
        if (net_role() != NR_OFF)
            net_after_frame();
        papp_sem_take(g_pres_done, PAPP_WAIT_FOREVER);
        g_pres_buf = px;
        papp_sem_give(g_pres_go);
        cur ^= 1;
    }
    net_close();

    papp_sem_take(g_pres_done, 1000);
    g_pres_buf = NULL;
    papp_sem_give(g_pres_go);
    papp_thread_join(pres, PAPP_WAIT_FOREVER, NULL);
    audio_stop();
    e3d_destroy(e);
    trk_free();
    kart_free_meshes();
    items_free_meshes();
    papp_sem_destroy(g_pres_go);
    papp_sem_destroy(g_pres_done);
    papp_free(fb[0]);
    papp_free(fb[1]);
    papp_disp_surface_destroy(g_surf);
    return 0;
}
