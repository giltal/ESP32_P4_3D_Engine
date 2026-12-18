/*
 * Carrot Peak — a rabbit skis down the mountain ahead of an avalanche, on the e3d engine.
 *
 * Steer down an endless piste, seen from behind. Collect carrots, jump over rocks and logs,
 * duck under the race banners, carve round trees and snowmen, and hit the ski jumps: the air
 * above them is full of carrots tied to balloons. Spin and flip in the air for points (land a
 * trick halfway round and you wipe out). Slalom gates, boost pads and three power-ups:
 * MAGNET (carrots fly to you), SHIELD (one free crash) and GOLDEN CARROT (double points).
 *
 * The avalanche is behind you all the time. Skiing at the slope's pace holds it; crashes slow
 * you and let it close in; carrots, boosts, tucking (ducking) and landed tricks win distance
 * back. When it catches you the run ends. The slope gets faster and busier with distance, and
 * every 800 m is a new stage: morning, noon, sunset, moonlight and a blizzard, then round again.
 *
 * Score: metres skied, plus carrots (10, balloon carrots 25), tricks, gates and big air, all
 * times the combo multiplier (X1 to X5, up one every 8 pickups or tricks in a row; a crash
 * resets it) and times 2 with the golden carrot.
 *
 * Controls:
 *   D-pad / left stick     steer
 *   A or R1                jump; in the air: spin
 *   B, L1 or D-pad down    duck (hold) = tuck, a little faster; in the air B: flip
 *   X / Y                  in the air: spin / flip
 *   START / SELECT         pause menu
 *   Touch: drag anywhere to steer; the JUMP box (bottom right) jumps and spins, the DUCK box
 *   (bottom left) ducks while held; the top-right corner pauses.
 *
 * Menus: the title menu (PLAY, MODE = Standard / High FPS, DITHER, SOUND, EXIT) and the pause
 * menu (the same settings, RESTART, QUIT TO TITLE, EXIT).
 * Records (best score, best distance, carrots ever, best combo) in /sd/data/gil.carrotpeak/records.txt,
 * settings in settings.txt there.
 *
 * Arguments: `auto` = the computer plays real runs (records are not kept), `fps` = show the
 *            frame rate, `hifps` = High FPS mode, `dither` = dithering on (neither is saved),
 *            `secs N` = exit after N s, `dist N` = start N metres down (later stages),
 *            `nosound`, `play` = straight into a run.
 */
#include "papp/papp.h"
#include "e3d.h"
#include "e3d_sprite.h"
#include "logo.h"   /* the title logo */
#include "../common/gmenu.h"

#include <math.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <sys/stat.h>

PAPP_MANIFEST(.id = "gil.carrotpeak", .name = "Carrot Peak", .version = PAPP_APP_VERSION, .main_stack = 32768);

#define W 400
#define H 240
#define DEG (180.f / (float)M_PI)
#define RAD ((float)M_PI / 180.f)
#define NC(a) ((int)(sizeof(a) / sizeof(a[0])))

static float frand(void) { return (float)rand() / (float)RAND_MAX; }
static float frange(float a, float b) { return a + (b - a) * frand(); }
static int irange(int a, int b) { return a + rand() % (b - a + 1); }
static float clampf(float v, float lo, float hi) { return v < lo ? lo : v > hi ? hi : v; }
static float approach(float v, float t, float d) { return v < t ? fminf(v + d, t) : fmaxf(v - d, t); }

static uint32_t mix_rgb(uint32_t a, uint32_t b, float t)
{
    t = clampf(t, 0, 1);
    int r = (int)((float)(a >> 16) + ((float)(b >> 16) - (float)(a >> 16)) * t);
    int g = (int)((float)((a >> 8) & 255) + ((float)((b >> 8) & 255) - (float)((a >> 8) & 255)) * t);
    int bl = (int)((float)(a & 255) + ((float)(b & 255) - (float)(a & 255)) * t);
    return ((uint32_t)r << 16) | ((uint32_t)g << 8) | (uint32_t)bl;
}
static uint32_t shade_rgb(uint32_t c, float k)
{
    int r = (int)fminf(255.f, (float)(c >> 16) * k), g = (int)fminf(255.f, (float)((c >> 8) & 255) * k),
        b = (int)fminf(255.f, (float)(c & 255) * k);
    return ((uint32_t)r << 16) | ((uint32_t)g << 8) | (uint32_t)b;
}
static uint16_t rgb565(uint32_t c) { return PAPP_RGB565((int)(c >> 16), (int)((c >> 8) & 255), (int)(c & 255)); }

/* ── Sound: a few synth voices ─────────────────────────────────────────── */
#define SR 22050
enum { WAVE_SQUARE, WAVE_TRI, WAVE_NOISE, WAVE_SAW };
typedef struct {
    int   left, delay, total;
    float ph, f, fmul, vol;
    int   wave;
} voice_t;
#define NVOICES 12
static voice_t g_voice[NVOICES];
static papp_mutex_t *g_snd_lock;
static papp_audio_stream_t *g_snd;
static volatile bool g_snd_quit;
static uint32_t g_noise = 0x1234567u;
static bool g_sound_on = true;

static void sfx_at(float f0, float f1, int ms, int wave, float vol, int delay_ms)
{
    if (!g_snd || !g_sound_on)
        return;
    papp_mutex_lock(g_snd_lock);
    int best = 0;
    for (int i = 0; i < NVOICES; i++) {
        if (g_voice[i].left == 0 && g_voice[i].delay == 0) {
            best = i;
            break;
        }
        if (g_voice[i].left < g_voice[best].left)
            best = i;
    }
    voice_t *v = &g_voice[best];
    int n = SR * ms / 1000;
    v->total = v->left = n > 0 ? n : 1;
    v->delay = SR * delay_ms / 1000;
    v->ph = 0;
    v->f = f0;
    v->fmul = powf(f1 / f0, 1.f / (float)v->total);
    v->vol = vol;
    v->wave = wave;
    papp_mutex_unlock(g_snd_lock);
}
static void sfx(float f0, float f1, int ms, int wave, float vol) { sfx_at(f0, f1, ms, wave, vol, 0); }

static void snd_carrot(int combo)
{
    float f = 880.f * powf(2.f, (float)(combo < 12 ? combo : 12) / 12.f);
    sfx(f, f * 1.5f, 70, WAVE_SQUARE, 0.07f);
    sfx_at(f * 1.5f, f * 2.f, 60, WAVE_TRI, 0.08f, 45);
}
static void snd_balloon(void) { sfx(900, 120, 90, WAVE_NOISE, 0.22f); sfx_at(1400, 1800, 70, WAVE_SQUARE, 0.06f, 40); }
static void snd_jump(void) { sfx(280, 760, 140, WAVE_TRI, 0.12f); sfx(1500, 500, 160, WAVE_NOISE, 0.06f); }
static void snd_land(void) { sfx(700, 120, 150, WAVE_NOISE, 0.16f); }
static void snd_crash(void) { sfx(400, 40, 600, WAVE_NOISE, 0.32f); sfx(200, 50, 350, WAVE_SQUARE, 0.10f); }
static void snd_trick(void) { sfx(500, 1500, 260, WAVE_SAW, 0.06f); }
static void snd_boost(void) { sfx(180, 1000, 450, WAVE_SAW, 0.08f); sfx(2000, 400, 400, WAVE_NOISE, 0.08f); }
static void snd_gate(void) { sfx(1320, 1320, 90, WAVE_TRI, 0.12f); sfx_at(1760, 1760, 90, WAVE_TRI, 0.10f, 70); }
static void snd_smash(void) { sfx(600, 60, 350, WAVE_NOISE, 0.26f); sfx(900, 1800, 150, WAVE_SQUARE, 0.05f); }
static void snd_arp(const float *f, int n, int step_ms, int wave, float vol)
{
    for (int i = 0; i < n; i++)
        sfx_at(f[i], f[i], step_ms + 20, wave, vol, i * step_ms);
}
static void snd_power(void) { static const float f[] = { 660, 830, 990, 1320, 1660 }; snd_arp(f, 5, 55, WAVE_SQUARE, 0.07f); }
static void snd_tricks_ok(void) { static const float f[] = { 990, 1250, 1480 }; snd_arp(f, 3, 70, WAVE_TRI, 0.12f); }
static void snd_stage(void) { static const float f[] = { 523, 659, 784, 1047, 784, 1047 }; snd_arp(f, 6, 110, WAVE_SQUARE, 0.07f); }
static void snd_over(void)
{
    static const float f[] = { 784, 659, 523, 392 };
    snd_arp(f, 4, 160, WAVE_TRI, 0.12f);
    sfx(140, 30, 2200, WAVE_NOISE, 0.42f);
}
static void snd_count(bool go) { float f = go ? 1320.f : 660.f; sfx(f, f, go ? 380 : 140, WAVE_SQUARE, 0.10f); }
static void snd_rumble(float k) { sfx(130, 55, 520, WAVE_NOISE, 0.10f + 0.32f * k); }

static int audio_main(void *arg)
{
    (void)arg;
    static int16_t buf[256];
    float lp = 0;
    while (!g_snd_quit && !papp_exit_requested()) {
        papp_mutex_lock(g_snd_lock);
        for (int i = 0; i < 256; i++) {
            g_noise = g_noise * 1664525u + 1013904223u;
            float nz = (float)(int32_t)g_noise * (1.f / 2147483648.f);
            float acc = 0;
            for (int k = 0; k < NVOICES; k++) {
                voice_t *v = &g_voice[k];
                if (!v->left)
                    continue;
                if (v->delay) {
                    v->delay--;
                    continue;
                }
                float env = (float)v->left / (float)v->total;
                env = env * (2.f - env);
                float s;
                if (v->wave == WAVE_NOISE) {
                    float k2 = clampf(v->f * (1.f / 2500.f), 0.01f, 1.f);
                    v->ph += (nz - v->ph) * k2;
                    s = v->ph * 1.6f;
                } else {
                    s = v->wave == WAVE_SQUARE ? (v->ph < 0.5f ? 1.f : -1.f)
                      : v->wave == WAVE_TRI    ? (v->ph < 0.5f ? 4.f * v->ph - 1.f : 3.f - 4.f * v->ph)
                                               : v->ph * 2.f - 1.f;
                    v->ph += v->f * (1.f / SR);
                    if (v->ph >= 1.f)
                        v->ph -= 1.f;
                }
                acc += s * v->vol * env;
                v->f *= v->fmul;
                v->left--;
            }
            lp += (acc - lp) * 0.6f;
            buf[i] = (int16_t)(clampf(lp, -1.f, 1.f) * 22000.f);
        }
        papp_mutex_unlock(g_snd_lock);
        papp_audio_write(g_snd, buf, 256, 100);
    }
    return 0;
}

/* ── Mesh building ───────────────────────────────────────────────────────────
 * A builder collects vertices and triangles, then bakes them into an e3d mesh.
 * Triangles are turned to face away from a given inside point. */
#define BMAX_V 6000
#define BMAX_T 6000
typedef struct {
    int nv, nt;
    float (*pos)[3];
    struct { uint16_t v[3]; uint32_t rgb; } *tri;
} builder_t;
static builder_t B;

static bool b_init(void)
{
    if (!B.pos)
        B.pos = papp_alloc(sizeof(float) * 3 * BMAX_V, PAPP_MEM_LARGE, 4);
    if (!B.tri)
        B.tri = papp_alloc(sizeof(B.tri[0]) * BMAX_T, PAPP_MEM_LARGE, 4);
    B.nv = B.nt = 0;
    return B.pos && B.tri;
}
static void b_free(void)
{
    papp_free(B.pos);
    papp_free(B.tri);
    B.pos = NULL;
    B.tri = NULL;
}
static void b_reset(void) { B.nv = B.nt = 0; }
static int b_v(float x, float y, float z)
{
    if (B.nv >= BMAX_V)
        return BMAX_V - 1;
    B.pos[B.nv][0] = x;
    B.pos[B.nv][1] = y;
    B.pos[B.nv][2] = z;
    return B.nv++;
}
static void b_tri(int a, int b, int c, uint32_t rgb, const float ctr[3])
{
    if (B.nt >= BMAX_T)
        return;
    float *p0 = B.pos[a], *p1 = B.pos[b], *p2 = B.pos[c];
    float u[3] = { p0[0] - p1[0], p0[1] - p1[1], p0[2] - p1[2] };
    float v[3] = { p2[0] - p1[0], p2[1] - p1[1], p2[2] - p1[2] };
    float n[3] = { u[1] * v[2] - u[2] * v[1], u[2] * v[0] - u[0] * v[2], u[0] * v[1] - u[1] * v[0] };
    float d[3] = { (p0[0] + p1[0] + p2[0]) / 3 - ctr[0], (p0[1] + p1[1] + p2[1]) / 3 - ctr[1],
                   (p0[2] + p1[2] + p2[2]) / 3 - ctr[2] };
    if (n[0] * d[0] + n[1] * d[1] + n[2] * d[2] < 0) {
        int s = a;
        a = c;
        c = s;
    }
    B.tri[B.nt].v[0] = (uint16_t)a;
    B.tri[B.nt].v[1] = (uint16_t)b;
    B.tri[B.nt].v[2] = (uint16_t)c;
    B.tri[B.nt].rgb = rgb;
    B.nt++;
}
static void b_quad(int a, int b, int c, int d, uint32_t rgb, const float ctr[3])
{
    b_tri(a, b, c, rgb, ctr);
    b_tri(a, c, d, rgb, ctr);
}
static void b_quad_n(int a, int b, int c, int d, uint32_t rgb, float nx, float ny, float nz)
{
    float ctr[3] = { (B.pos[a][0] + B.pos[c][0]) * 0.5f - nx * 10.f, (B.pos[a][1] + B.pos[c][1]) * 0.5f - ny * 10.f,
                     (B.pos[a][2] + B.pos[c][2]) * 0.5f - nz * 10.f };
    b_quad(a, b, c, d, rgb, ctr);
}
static e3d_mesh *b_bake(float crease)
{
    if (B.nt == 0)
        return NULL;
    e3d_mesh *m = e3d_mesh_create(B.nv, B.nt);
    if (!m)
        return NULL;
    memcpy(m->pos, B.pos, sizeof(float) * 3 * (size_t)B.nv);
    for (int i = 0; i < B.nt; i++) {
        e3d_tri *t = &m->tris[i];
        t->v[0] = B.tri[i].v[0];
        t->v[1] = B.tri[i].v[1];
        t->v[2] = B.tri[i].v[2];
        t->r = (uint8_t)(B.tri[i].rgb >> 16);
        t->g = (uint8_t)(B.tri[i].rgb >> 8);
        t->b = (uint8_t)B.tri[i].rgb;
    }
    e3d_mesh_finish(m, crease);
    return m;
}
static void b_box(float x0, float y0, float z0, float x1, float y1, float z1, uint32_t rgb, uint32_t top_rgb)
{
    int v[8];
    for (int i = 0; i < 8; i++)
        v[i] = b_v((i & 1) ? x1 : x0, (i & 2) ? y1 : y0, (i & 4) ? z1 : z0);
    float c[3] = { (x0 + x1) * 0.5f, (y0 + y1) * 0.5f, (z0 + z1) * 0.5f };
    b_quad(v[0], v[1], v[5], v[4], shade_rgb(rgb, 0.8f), c);
    b_quad(v[2], v[3], v[7], v[6], top_rgb, c);
    b_quad(v[0], v[1], v[3], v[2], rgb, c);
    b_quad(v[4], v[5], v[7], v[6], rgb, c);
    b_quad(v[0], v[2], v[6], v[4], shade_rgb(rgb, 0.92f), c);
    b_quad(v[1], v[3], v[7], v[5], shade_rgb(rgb, 0.92f), c);
}
/* a square beam from p to q, w thick */
static void b_beam(float px, float py, float pz, float qx, float qy, float qz, float w, uint32_t rgb)
{
    float d[3] = { qx - px, qy - py, qz - pz };
    float l = sqrtf(d[0] * d[0] + d[1] * d[1] + d[2] * d[2]);
    if (l < 1e-4f)
        return;
    for (int i = 0; i < 3; i++)
        d[i] /= l;
    float a[3] = { 0, 0, 1 };
    if (fabsf(d[2]) > 0.9f) {
        a[0] = 1;
        a[2] = 0;
    }
    float u[3] = { d[1] * a[2] - d[2] * a[1], d[2] * a[0] - d[0] * a[2], d[0] * a[1] - d[1] * a[0] };
    float ul = sqrtf(u[0] * u[0] + u[1] * u[1] + u[2] * u[2]);
    for (int i = 0; i < 3; i++)
        u[i] *= w * 0.5f / ul;
    float v[3] = { d[1] * u[2] - d[2] * u[1], d[2] * u[0] - d[0] * u[2], d[0] * u[1] - d[1] * u[0] };
    int vi[8];
    for (int i = 0; i < 8; i++) {
        float su = (i & 1) ? 1.f : -1.f, sv = (i & 2) ? 1.f : -1.f;
        float bx = (i & 4) ? qx : px, by = (i & 4) ? qy : py, bz = (i & 4) ? qz : pz;
        vi[i] = b_v(bx + u[0] * su + v[0] * sv, by + u[1] * su + v[1] * sv, bz + u[2] * su + v[2] * sv);
    }
    float c[3] = { (px + qx) * 0.5f, (py + qy) * 0.5f, (pz + qz) * 0.5f };
    b_quad(vi[0], vi[1], vi[5], vi[4], rgb, c);
    b_quad(vi[2], vi[3], vi[7], vi[6], shade_rgb(rgb, 0.85f), c);
    b_quad(vi[0], vi[2], vi[6], vi[4], shade_rgb(rgb, 0.93f), c);
    b_quad(vi[1], vi[3], vi[7], vi[5], rgb, c);
    b_quad(vi[0], vi[1], vi[3], vi[2], rgb, c);
    b_quad(vi[4], vi[5], vi[7], vi[6], rgb, c);
}
/* an ellipsoid of S slices and K stacks, rolled by roll degrees around x; top_rgb above top_y */
static void b_ellip(float cx, float cy, float cz, float rx, float ry, float rz, int S, int K, uint32_t rgb,
                    float roll, float noise, uint32_t top_rgb, float top_y)
{
    float cr = cosf(roll * RAD), sr = sinf(roll * RAD);
    int base = B.nv;
    for (int k = 0; k <= K; k++) {
        float th = (float)k / (float)K * (float)M_PI;
        int cnt = (k == 0 || k == K) ? 1 : S;
        for (int s = 0; s < cnt; s++) {
            float ph = (float)s / (float)S * 2.f * (float)M_PI + (k & 1) * (float)M_PI / (float)S;
            float n = 1.f + (noise > 0 && k > 0 && k < K ? frange(-noise, noise) : 0.f);
            float x = sinf(th) * cosf(ph) * rx * n, y = cosf(th) * ry * n, z = sinf(th) * sinf(ph) * rz * n;
            b_v(cx + x, cy + y * cr - z * sr, cz + y * sr + z * cr);
        }
    }
    float c[3] = { cx, cy, cz };
    /* ring k (1..K-1) starts at base + 1 + (k-1)*S; poles at base and base + 1 + (K-1)*S */
    int bot = base + 1 + (K - 1) * S;
    for (int k = 1; k <= K; k++)
        for (int s = 0; s < S; s++) {
            int s1 = (s + 1) % S;
            int a0 = k == 1 ? base : base + 1 + (k - 2) * S + s, a1 = k == 1 ? base : base + 1 + (k - 2) * S + s1;
            int b0 = k == K ? bot : base + 1 + (k - 1) * S + s, b1 = k == K ? bot : base + 1 + (k - 1) * S + s1;
            float ym = (B.pos[a0][1] + B.pos[b0][1]) * 0.5f;
            uint32_t col = ym > top_y ? top_rgb : rgb;
            if (k == 1)
                b_tri(a0, b0, b1, col, c);
            else if (k == K)
                b_tri(a0, a1, b0, col, c);
            else
                b_quad(a0, a1, b1, b0, col, c);
        }
}
/* a cone with the base ring at y0 (radius r) and the apex at y1 */
static void b_cone(float cx, float cz, float y0, float y1, float r, int S, uint32_t rgb, bool cap)
{
    int ring = B.nv;
    for (int s = 0; s < S; s++) {
        float a = (float)s / (float)S * 2.f * (float)M_PI;
        b_v(cx + cosf(a) * r, y0, cz + sinf(a) * r);
    }
    int ap = b_v(cx, y1, cz);
    float c[3] = { cx, (y0 * 2 + y1) / 3.f, cz };
    for (int s = 0; s < S; s++)
        b_tri(ring + s, ring + (s + 1) % S, ap, (s & 1) ? rgb : shade_rgb(rgb, 0.9f), c);
    if (cap) {
        int mid = b_v(cx, y0, cz);
        float c2[3] = { cx, y0 + (y1 - y0) * 0.3f, cz };
        for (int s = 0; s < S; s++)
            b_tri(ring + s, ring + (s + 1) % S, mid, shade_rgb(rgb, 0.7f), c2);
    }
}
static void b_octa(float cx, float cy, float cz, float rx, float ry, float rz, uint32_t rgb)
{
    int v[6] = { b_v(cx + rx, cy, cz), b_v(cx - rx, cy, cz), b_v(cx, cy + ry, cz),
                 b_v(cx, cy - ry, cz), b_v(cx, cy, cz + rz), b_v(cx, cy, cz - rz) };
    float c[3] = { cx, cy, cz };
    for (int i = 0; i < 8; i++)
        b_tri(v[(i & 1) ? 0 : 1], v[(i & 2) ? 2 : 3], v[(i & 4) ? 4 : 5], (i & 2) ? rgb : shade_rgb(rgb, 0.75f), c);
}

/* ── Matrices ──────────────────────────────────────────────────────────── */
static e3d_mat m_trans(float x, float y, float z)
{
    e3d_mat m;
    e3d_move(&m, x, y, z);
    return m;
}
/* yaw: +x turns towards +z; pitch: +x turns towards +y (nose up); roll: +y turns towards +z */
static e3d_mat m_ry(float deg)
{
    float c = cosf(deg * RAD), s = sinf(deg * RAD);
    e3d_mat m;
    e3d_identity(&m);
    m.m[0][0] = c; m.m[0][2] = -s;
    m.m[2][0] = s; m.m[2][2] = c;
    return m;
}
static e3d_mat m_rz(float deg)
{
    float c = cosf(deg * RAD), s = sinf(deg * RAD);
    e3d_mat m;
    e3d_identity(&m);
    m.m[0][0] = c; m.m[0][1] = -s;
    m.m[1][0] = s; m.m[1][1] = c;
    return m;
}
static e3d_mat m_rx(float deg)
{
    float c = cosf(deg * RAD), s = sinf(deg * RAD);
    e3d_mat m;
    e3d_identity(&m);
    m.m[1][1] = c; m.m[1][2] = -s;
    m.m[2][1] = s; m.m[2][2] = c;
    return m;
}
static e3d_mat m_scale(float s)
{
    e3d_mat m;
    e3d_scale(&m, s, s, s);
    return m;
}
static e3d_mat mmul(e3d_mat a, e3d_mat b)
{
    e3d_mul(&a, &b);
    return a;
}
static e3d_mat mat_at(float x, float y, float z, float yaw, float s)
{
    e3d_mat m = mmul(m_trans(x, y, z), m_ry(yaw));
    if (s != 1.f)
        m = mmul(m, m_scale(s));
    return m;
}

/* ── The slope ─────────────────────────────────────────────────────────────
 * x runs down the slope (the rabbit skis along +x), z across (right), y up. The piste is
 * flat (the e3d floor); the camera's pitch and the speed make the hill. */
#define PISTE     70.f            /* the groomed piste: |z| < PISTE */
#define EDGE_Z    80.f            /* the rabbit can go this far out */
#define FLOOR_ROW 50.f            /* the floor's rows across the slope */
#define FLOOR_X0  -150.f
#define FLOOR_NR  26
#define STRIP_L   600.f           /* the trees beside the piste repeat every STRIP_L */
#define STAGE_M   800.f           /* metres per stage */
#define UNITS_M   10.f            /* world units per metre */

typedef struct {
    const char *name;
    uint32_t sky_top, sky_hz, mtn, mtn_snow, haze;
    uint32_t piste_a, piste_b, off_a, off_b, edge;
    uint32_t light;
    float ambient;
    int flakes;
    bool stars;
    float fog;
} stage_t;
static const stage_t k_stage[] = {
    { "MORNING POWDER", 0x3A78D0, 0xC8E6FF, 0x7088B8, 0xF4F8FF, 0xDCE8F6,
      0xF6F9FF, 0xE6EEF9, 0xDCE5F2, 0xD0DBEC, 0x9CB8E0, 0xFFF8F0, 0.55f, 0, false, 0 },
    { "BLUEBIRD BOWL", 0x1458C0, 0x9CD4FF, 0x5C78A8, 0xFFFFFF, 0xD6E6F8,
      0xFFFFFF, 0xEEF4FC, 0xE0E9F6, 0xD4DFF0, 0xF08040, 0xFFFFFF, 0.52f, 0, false, 0 },
    { "SUNSET RIDGE", 0x3A2868, 0xFF9C60, 0x6A4278, 0xFFD8C0, 0xF0C0B0,
      0xFFE6D8, 0xF6D6CA, 0xE8C4BC, 0xDEB8B2, 0xA060C0, 0xFFC8A0, 0.50f, 0, false, 0 },
    { "MOONLIGHT RUN", 0x040820, 0x1E3062, 0x141C3A, 0x6A7AA8, 0x5A6A98,
      0x8C9CC8, 0x7E8EBC, 0x6C7CAC, 0x6272A0, 0x50E0FF, 0xA8C0FF, 0.62f, 40, true, 0 },
    { "BLIZZARD PASS", 0x8896A8, 0xD4DCE4, 0xA4ACBC, 0xE8ECF0, 0xDCE2E8,
      0xF2F5F8, 0xE6EBF0, 0xDCE2E8, 0xD2D9E0, 0xFF6060, 0xF0F4FF, 0.60f, 260, false, 0 },
};
#define NSTAGE NC(k_stage)

/* meshes */
#define NSEG 6                  /* the strip in pieces, so no piece reaches back past the camera */
static e3d_mesh *m_floor[NSTAGE], *m_strip[NSEG], *m_tree, *m_rock, *m_log, *m_hlog, *m_banner, *m_snowman, *m_ramp,
                *m_boost, *m_flag, *m_carrot, *m_balloon, *m_magnet, *m_gem, *m_part, *m_ball, *m_bubble;
static e3d_mesh *m_skis, *m_body, *m_head, *m_ear;

/* a pine tree, base at the origin, h tall */
static void b_tree(float x, float z, float h, uint32_t green)
{
    float r = h * 0.36f;
    b_cone(x, z, 0, h * 0.3f, 2.2f, 4, 0x5A3A22, false);
    for (int t = 0; t < 3; t++) {
        float y0 = h * (0.14f + 0.25f * (float)t), y1 = y0 + h * 0.42f, rr = r * (1.f - 0.26f * (float)t);
        b_cone(x, z, y0, y1, rr, 6, t == 2 ? mix_rgb(green, 0xFFFFFF, 0.55f) : shade_rgb(green, 1.f - 0.1f * (float)t), false);
    }
}

static void make_floor(int si)
{
    const stage_t *s = &k_stage[si];
    /* a trapezoid, as wide as the view at each distance (the camera is 16..116 past its start):
     * no huge triangles beside the camera, where the near plane cuts them */
    static const float zc[] = { -1.f, -EDGE_Z - 8.f, -PISTE - 2.f, PISTE + 2.f, EDGE_Z + 8.f, 1.f };
    b_reset();
    for (int i = 0; i < FLOOR_NR; i++) {
        float x0 = FLOOR_X0 + (float)i * FLOOR_ROW, x1 = x0 + FLOOR_ROW;
        float hw0 = fmaxf(EDGE_Z + 30.f, 120.f + 0.95f * (x0 + 30.f)), hw1 = fmaxf(EDGE_Z + 30.f, 120.f + 0.95f * (x1 + 30.f));
        for (int c = 0; c < NC(zc) - 1; c++) {
            uint32_t col;
            if (c == 2)
                col = (i & 1) ? s->piste_b : s->piste_a;
            else if (c == 1 || c == 3)
                col = (i & 1) ? s->edge : mix_rgb(s->edge, s->piste_a, 0.55f);
            else
                col = (i & 1) ? s->off_b : s->off_a;
            float za0 = c == 0 ? -hw0 : zc[c], za1 = c == 0 ? -hw1 : zc[c];
            float zb0 = c == 4 ? hw0 : zc[c + 1], zb1 = c == 4 ? hw1 : zc[c + 1];
            int a = b_v(x0, 0, za0), b = b_v(x1, 0, za1), cc = b_v(x1, 0, zb1), d = b_v(x0, 0, zb0);
            b_quad_n(a, b, cc, d, col, 0, 1, 0);
        }
    }
    m_floor[si] = b_bake(0);
}

static bool make_meshes(void)
{
    srand(4242);
    for (int i = 0; i < NSTAGE; i++)
        make_floor(i);

    /* the trees and marker poles beside the piste: a strip of STRIP_L in NSEG pieces, each with
     * its origin at its own start */
    for (int sg = 0; sg < NSEG; sg++) {
        b_reset();
        float L = STRIP_L / NSEG;
        for (int side = -1; side <= 1; side += 2) {
            for (int k = 0; k < 3; k++) {
                float x = ((float)k + frange(0.1f, 0.9f)) * (L / 3.f);
                float z = (float)side * frange(100.f, 230.f);
                b_tree(x, z, frange(34.f, 58.f), frand() < 0.5f ? 0x2C6A3C : 0x245A40);
            }
            float z = (float)side * (EDGE_Z + 6.f);
            b_cone(L * 0.5f, z, 0, 7.f, 1.1f, 4, 0x202020, false);
            b_cone(L * 0.5f, z, 6.f, 14.f, 1.0f, 4, 0xFF6A10, false);
        }
        m_strip[sg] = b_bake(0);
    }

    b_reset();
    b_tree(0, 0, 46.f, 0x2C6A3C);
    m_tree = b_bake(0);

    /* a rock with snow on top */
    b_reset();
    b_ellip(0, 3.5f, 0, 9.f, 6.5f, 8.f, 7, 4, 0x7C828E, 0, 0.18f, 0xF0F4FA, 6.5f);
    m_rock = b_bake(50);

    /* logs across the slope: full width and half width, snow along the top */
    for (int full = 0; full < 2; full++) {
        b_reset();
        float hl = full ? 95.f : 48.f, r = 4.2f;
        const int S = 8;
        int r0 = B.nv;
        for (int s = 0; s < S; s++) {
            float a = (float)s / S * 2.f * (float)M_PI;
            b_v(cosf(a) * r, r + sinf(a) * r, -hl);
        }
        int r1 = B.nv;
        for (int s = 0; s < S; s++) {
            float a = (float)s / S * 2.f * (float)M_PI;
            b_v(cosf(a) * r, r + sinf(a) * r, hl);
        }
        float c[3] = { 0, r, 0 };
        for (int s = 0; s < S; s++) {
            int s1 = (s + 1) % S;
            float ym = (B.pos[r0 + s][1] + B.pos[r0 + s1][1]) * 0.5f;
            uint32_t col = ym > r * 1.6f ? 0xF4F8FF : (s & 1) ? 0x7A4E2C : 0x6A4226;
            b_quad(r0 + s, r0 + s1, r1 + s1, r1 + s, col, c);
        }
        int e0 = b_v(0, r, -hl), e1 = b_v(0, r, hl);
        for (int s = 0; s < S; s++) {
            int s1 = (s + 1) % S;
            b_tri(r0 + s, r0 + s1, e0, 0xD8B080, c);
            b_tri(r1 + s, r1 + s1, e1, 0xD8B080, c);
        }
        if (full)
            m_log = b_bake(30);
        else
            m_hlog = b_bake(30);
    }

    /* the race banner to duck under: two posts and a striped bar 13..21 high */
    b_reset();
    for (int side = -1; side <= 1; side += 2)
        b_box(-1.5f, 0, (float)side * 92.f - 1.5f, 1.5f, 24.f, (float)side * 92.f + 1.5f, 0x404850, 0x404850);
    for (int k = 0; k < 10; k++) {
        float z0 = -90.f + (float)k * 18.f;
        b_box(-0.8f, 13.5f, z0, 0.8f, 21.f, z0 + 18.f, (k & 1) ? 0xFFFFFF : 0xE82828, (k & 1) ? 0xFFFFFF : 0xE82828);
    }
    m_banner = b_bake(0);

    /* a snowman: three balls, coal eyes, a carrot nose, a hat */
    b_reset();
    b_ellip(0, 7.f, 0, 8.5f, 7.5f, 8.5f, 8, 5, 0xF4F8FF, 0, 0, 0, 99.f);
    b_ellip(0, 18.f, 0, 6.2f, 5.6f, 6.2f, 8, 5, 0xF4F8FF, 0, 0, 0, 99.f);
    b_ellip(0, 26.5f, 0, 4.4f, 4.2f, 4.4f, 7, 4, 0xF8FAFF, 0, 0, 0, 99.f);
    b_octa(-3.9f, 27.5f, -1.6f, 0.7f, 0.7f, 0.7f, 0x101010);
    b_octa(-3.9f, 27.5f, 1.6f, 0.7f, 0.7f, 0.7f, 0x101010);
    {
        int ring = B.nv;
        for (int s = 0; s < 5; s++) {
            float a = (float)s / 5.f * 2.f * (float)M_PI;
            b_v(-3.6f, 26.f + cosf(a) * 0.9f, sinf(a) * 0.9f);
        }
        int tip = b_v(-9.f, 25.6f, 0);
        float c[3] = { -5.f, 26.f, 0 };
        for (int s = 0; s < 5; s++)
            b_tri(ring + s, ring + (s + 1) % 5, tip, 0xFF7A10, c);
    }
    b_box(-3.4f, 29.8f, -3.4f, 3.4f, 30.8f, 3.4f, 0x202028, 0x303038);
    b_box(-2.4f, 30.8f, -2.4f, 2.4f, 35.f, 2.4f, 0x202028, 0x303038);
    b_box(-2.5f, 31.f, -2.5f, 2.5f, 32.2f, 2.5f, 0xD02020, 0xD02020);
    b_beam(0, 18.f, 5.5f, 1.f, 24.f, 13.f, 1.1f, 0x5A3A22);
    b_beam(0, 18.f, -5.5f, 1.f, 24.f, -13.f, 1.1f, 0x5A3A22);
    m_snowman = b_bake(55);

    /* the ski jump: a curved ramp 44 long rising to 11, 40 wide */
    b_reset();
    {
        const int N = 6;
        int top[N + 1][2], bot[N + 1][2];
        for (int i = 0; i <= N; i++) {
            float t = (float)i / N, x = t * 44.f, y = 11.f * t * t * (1.4f - 0.4f * t);
            for (int s = 0; s < 2; s++) {
                float z = s ? 20.f : -20.f;
                top[i][s] = b_v(x, y + 0.2f, z);
                bot[i][s] = b_v(x, 0, z);
            }
        }
        float c[3] = { 30.f, 2.f, 0 };
        for (int i = 0; i < N; i++) {
            b_quad(top[i][0], top[i + 1][0], top[i + 1][1], top[i][1], (i & 1) ? 0xB8D4FF : 0x90B8F0, c);
            b_quad(top[i][0], top[i + 1][0], bot[i + 1][0], bot[i][0], 0x4070D0, c);
            b_quad(top[i][1], top[i + 1][1], bot[i + 1][1], bot[i][1], 0x4070D0, c);
        }
        b_quad(top[N][0], top[N][1], bot[N][1], bot[N][0], 0x2850A8, c);
        /* the lip: orange stripes on the edges */
        b_box(40.f, 11.f, -21.f, 45.f, 12.2f, -18.f, 0xFF6A10, 0xFF8A30);
        b_box(40.f, 11.f, 18.f, 45.f, 12.2f, 21.f, 0xFF6A10, 0xFF8A30);
    }
    m_ramp = b_bake(0);

    /* a boost pad: three chevrons lying on the snow */
    b_reset();
    for (int k = 0; k < 3; k++) {
        float x = (float)k * 11.f;
        for (int s = -1; s <= 1; s += 2) {
            int a = b_v(x, 0.4f, 0), b = b_v(x + 5.f, 0.4f, 0), c = b_v(x - 6.f, 0.4f, (float)s * 12.f),
                d = b_v(x - 11.f, 0.4f, (float)s * 12.f);
            b_quad_n(a, b, c, d, k == 1 ? 0xFFE020 : 0x20E0FF, 0, 1, 0);
        }
    }
    m_boost = b_bake(0);

    /* a slalom flag: a pole and a pennant (coloured per object) */
    b_reset();
    b_box(-0.7f, 0, -0.7f, 0.7f, 26.f, 0.7f, 0xFFFFFF, 0xFFFFFF);
    {
        int a = b_v(0, 25.f, 0), b = b_v(0, 15.f, 0), c = b_v(-0.5f, 20.f, -10.f), d = b_v(0.5f, 20.f, -10.f);
        float f1[3] = { 3.f, 20.f, -3.f }, f2[3] = { -3.f, 20.f, -3.f };
        b_tri(a, b, c, 0xFFFFFF, f1);
        b_tri(a, b, d, 0xFFFFFF, f2);
    }
    m_flag = b_bake(0);

    /* a carrot, tip down, leaves on top (about 13 tall, origin at the middle) */
    b_reset();
    b_cone(0, 0, 4.f, -8.f, 2.8f, 6, 0xFF7A10, true);
    {
        for (int k = 0; k < 3; k++) {
            float a = (float)k * 120.f * RAD;
            b_beam(0, 4.f, 0, cosf(a) * 1.8f, 9.f, sinf(a) * 1.8f, 1.4f, k == 1 ? 0x40C040 : 0x2EA030);
        }
    }
    m_carrot = b_bake(40);

    /* a balloon with its knot and string; the carrot hangs 22 below the balloon's middle */
    b_reset();
    b_ellip(0, 0, 0, 6.5f, 7.8f, 6.5f, 7, 5, 0xFFFFFF, 0, 0, 0, 99.f);
    b_octa(0, -8.4f, 0, 1.1f, 1.1f, 1.1f, 0xFFFFFF);
    b_beam(0, -8.f, 0, 0, -20.f, 0, 0.5f, 0xFFFFFF);
    m_balloon = b_bake(70);

    /* a magnet: a red U with silver tips */
    b_reset();
    b_box(-1.5f, -5.f, -5.f, 1.5f, -2.f, 5.f, 0xE02020, 0xF03030);
    b_box(-1.5f, -2.f, -5.f, 1.5f, 5.f, -2.f, 0xE02020, 0xF03030);
    b_box(-1.5f, -2.f, 2.f, 1.5f, 5.f, 5.f, 0xE02020, 0xF03030);
    b_box(-1.6f, 5.f, -5.1f, 1.6f, 7.5f, -1.9f, 0xE0E4EC, 0xFFFFFF);
    b_box(-1.6f, 5.f, 1.9f, 1.6f, 7.5f, 5.1f, 0xE0E4EC, 0xFFFFFF);
    m_magnet = b_bake(0);

    b_reset();
    b_octa(0, 0, 0, 5.f, 7.f, 5.f, 0xFFFFFF);
    m_gem = b_bake(0);

    b_reset();
    b_octa(0, 0, 0, 1.f, 1.f, 1.f, 0xFFFFFF);
    m_part = b_bake(0);

    m_ball = e3d_mesh_sphere(1.f, 12, 8, 240, 246, 255);
    m_bubble = e3d_mesh_sphere(1.f, 8, 5, 80, 220, 255);

    /* ── the rabbit ──
     * skis: origin under the boots, x forward */
    b_reset();
    for (int s = -1; s <= 1; s += 2) {
        float z = (float)s * 4.2f;
        b_box(-15.f, 0, z - 1.6f, 14.f, 1.1f, z + 1.6f, 0x1E58E0, 0x2E70FF);
        b_beam(13.f, 0.6f, z, 18.f, 3.2f, z, 2.6f, 0x2E70FF);
        b_box(-3.f, 1.1f, z - 2.1f, 4.f, 5.f, z + 2.1f, 0x303848, 0x404858);
    }
    m_skis = b_bake(0);

    /* body: origin at the hips; legs below, torso, scarf, arms and poles, the tail */
    b_reset();
    for (int s = -1; s <= 1; s += 2) {
        float z = (float)s * 3.0f;
        b_box(-2.f, -8.f, z - 1.8f, 2.f, 0.5f, z + 1.8f, 0x283452, 0x303C5C);
    }
    {
        int v[8];
        for (int i = 0; i < 8; i++) {
            bool top = i & 4;
            float sx = (i & 1) ? 1.f : -1.f, sz = (i & 2) ? 1.f : -1.f;
            v[i] = b_v(sx * (top ? 3.2f : 4.0f), top ? 10.5f : -0.5f, sz * (top ? 4.0f : 4.8f));
        }
        float c[3] = { 0, 5.f, 0 };
        b_quad(v[4], v[5], v[7], v[6], 0xE83A30, c);
        b_quad(v[0], v[1], v[5], v[4], 0xD83028, c);
        b_quad(v[2], v[3], v[7], v[6], 0xD83028, c);
        b_quad(v[0], v[2], v[6], v[4], 0xC82A24, c);
        b_quad(v[1], v[3], v[7], v[5], 0xF04838, c);
        b_quad(v[0], v[1], v[3], v[2], 0xB02420, c);
    }
    b_box(-3.6f, 9.6f, -4.4f, 3.6f, 12.f, 4.4f, 0xFFC020, 0xFFD040);
    b_box(-6.5f, 5.5f, 1.2f, -3.4f, 11.f, 3.2f, 0xFFC020, 0xFFD040);   /* the scarf's end, behind */
    for (int s = -1; s <= 1; s += 2) {
        float z = (float)s * 5.4f;
        b_beam(0, 10.f, z, 3.0f, 3.5f, z * 1.08f, 2.6f, 0xE83A30);
        b_box(2.f, 1.6f, z * 1.08f - 1.6f, 5.f, 4.4f, z * 1.08f + 1.6f, 0x303848, 0x404858);
        b_beam(3.6f, 3.f, z * 1.08f, -9.f, -11.f, z * 1.3f, 0.8f, 0xC0C8D0);
    }
    b_ellip(-4.6f, 1.2f, 0, 2.8f, 2.8f, 2.8f, 6, 4, 0xFFFFFF, 0, 0, 0, 99.f);   /* the tail */
    m_body = b_bake(50);

    /* head: origin at the neck */
    b_reset();
    b_ellip(0.4f, 4.8f, 0, 4.6f, 4.4f, 4.5f, 8, 5, 0xF2E6D6, 0, 0, 0, 99.f);
    b_ellip(3.9f, 3.4f, 0, 2.4f, 2.0f, 2.6f, 6, 4, 0xFFF8F0, 0, 0, 0, 99.f);
    b_octa(6.2f, 4.2f, 0, 0.9f, 0.8f, 1.0f, 0xFF80A0);
    b_octa(3.7f, 6.4f, -2.1f, 0.9f, 1.1f, 0.8f, 0x101018);
    b_octa(3.7f, 6.4f, 2.1f, 0.9f, 1.1f, 0.8f, 0x101018);
    /* goggles pushed up on the forehead */
    b_box(-0.5f, 7.6f, -4.6f, 3.2f, 9.0f, 4.6f, 0x20C8FF, 0x60E0FF);
    m_head = b_bake(55);

    /* an ear: origin at its base, 13 long, pink inside facing +x */
    b_reset();
    b_ellip(0, 6.5f, 0, 1.5f, 6.5f, 2.1f, 6, 4, 0xF2E6D6, 0, 0, 0, 99.f);
    b_ellip(0.9f, 6.5f, 0, 0.8f, 5.0f, 1.3f, 5, 4, 0xFF9EB4, 0, 0, 0, 99.f);
    m_ear = b_bake(60);

    srand((unsigned)papp_time_us());
    bool ok = m_tree && m_rock && m_log && m_hlog && m_banner && m_snowman && m_ramp && m_boost && m_flag &&
              m_carrot && m_balloon && m_magnet && m_gem && m_part && m_ball && m_bubble && m_skis && m_body && m_head && m_ear;
    for (int i = 0; i < NSTAGE; i++)
        ok = ok && m_floor[i];
    for (int i = 0; i < NSEG; i++)
        ok = ok && m_strip[i];
    return ok;
}

static void free_meshes(void)
{
    for (int i = 0; i < NSEG; i++)
        if (m_strip[i])
            e3d_mesh_free(m_strip[i]);
    e3d_mesh *all[] = { m_tree, m_rock, m_log, m_hlog, m_banner, m_snowman, m_ramp, m_boost, m_flag,
                        m_carrot, m_balloon, m_magnet, m_gem, m_part, m_ball, m_bubble, m_skis, m_body, m_head, m_ear };
    for (int i = 0; i < NC(all); i++)
        if (all[i])
            e3d_mesh_free(all[i]);
    for (int i = 0; i < NSTAGE; i++)
        if (m_floor[i])
            e3d_mesh_free(m_floor[i]);
}

/* ── The world ─────────────────────────────────────────────────────────── */
enum { O_CARROT, O_BALLOON, O_ROCK, O_LOG, O_HLOG, O_BANNER, O_TREE, O_SNOWMAN, O_RAMP, O_BOOST, O_FLAG, O_PWR };
enum { P_MAGNET, P_SHIELD, P_GOLD };
typedef struct {
    bool  on, hit;
    uint8_t type, sub;        /* sub: balloon colour, power kind, gate number, log side */
    float x, y, z, t;
} obj_t;
#define MAX_OBJ 200
static obj_t g_obj[MAX_OBJ];

typedef struct {
    float x, y, z, vx, vy, vz, life, max, size, grav;
    uint32_t rgb;
} part_t;
#define MAX_PART 72
static part_t g_part[MAX_PART];

typedef struct {
    float x, y, z, t;
    char  s[20];
    uint16_t col;
} pop_t;
#define MAX_POP 10
static pop_t g_pop[MAX_POP];

enum { ST_TITLE, ST_COUNT, ST_RUN, ST_OVER };
static int   g_state = ST_TITLE;
static float g_state_t, g_time;
static bool  g_demo = true, g_auto, g_show_fps;
static bool  g_fast, g_dither;              /* High FPS and dithering as used now ... */
static bool  g_fast_set, g_dither_set;      /* ... and as saved */

/* the rabbit */
static float g_px, g_py, g_pz, g_vy, g_vz, g_spd, g_prev_px;
static bool  g_air, g_duck, g_on_ramp, g_pop_ready;
static float g_air_t, g_crash_t, g_invuln_t, g_boost_t, g_land_t, g_duck_k, g_ear_wob, g_ear_v;
static int   g_trick;                       /* 0 none, 1 spin, 2 flip */
static float g_trick_k;                     /* progress of the trick, 0..1 */
static float g_spin, g_flip;                /* the rabbit's angles from tricks */
static int   g_air_tricks, g_air_pts;
static char  g_air_name[24];
static float g_steer_vis;
static int   g_jump_buf;                    /* a jump pressed just before landing (frames) */

/* the run */
static float g_gap;                         /* the avalanche's distance behind */
static float g_next_x;                      /* where the next pattern goes */
static int   g_score, g_carrots, g_combo, g_best_combo_run, g_tricks_run;
static float g_magnet_t, g_shield_t, g_gold_t;
static bool  g_shield;
static int   g_stage = -1;
static int   g_gate_run, g_gate_next;       /* the slalom: gates made in a row, the next gate */
static float g_shake, g_flash, g_rumble_t;
static char  g_msg[32], g_msg2[32];
static float g_msg_t;
static uint16_t g_msg_col;
static bool  g_new_best;
static int   g_hint_mask;                   /* the hints shown this run */
static const char *g_hint;
static float g_hint_t;

/* records */
static int   g_best_score, g_best_dist, g_total_carrots, g_best_combo;

static float dist_m(void) { return fmaxf(0.f, g_px) / UNITS_M; }
static float cruise(void) { return fminf(105.f + dist_m() * 0.034f, 210.f); }
static int mult(void) { int m = 1 + g_combo / 8; return m > 5 ? 5 : m; }

static void note(const char *a, const char *b, float t, uint16_t col)
{
    snprintf(g_msg, sizeof g_msg, "%s", a);
    snprintf(g_msg2, sizeof g_msg2, "%s", b ? b : "");
    g_msg_t = t;
    g_msg_col = col;
}

static obj_t *add_obj(int type, float x, float y, float z, int sub)
{
    for (int i = 0; i < MAX_OBJ; i++)
        if (!g_obj[i].on) {
            g_obj[i] = (obj_t){ .on = true, .type = (uint8_t)type, .sub = (uint8_t)sub, .x = x, .y = y, .z = z,
                                .t = frange(0, 6.f) };
            return &g_obj[i];
        }
    return NULL;
}

static void burst(float x, float y, float z, int n, uint32_t rgb, float sp, float size, float grav)
{
    for (int k = 0; k < n; k++) {
        part_t *p = NULL;
        float least = 1e9f;
        for (int i = 0; i < MAX_PART; i++) {
            if (g_part[i].life <= 0) {
                p = &g_part[i];
                break;
            }
            if (g_part[i].life < least) {
                least = g_part[i].life;
                p = &g_part[i];
            }
        }
        float a = frange(0, 2.f * (float)M_PI), e = frange(-0.2f, 1.f);
        float l = frange(0.6f, 1.6f) * 0.7f;
        *p = (part_t){ .x = x, .y = y, .z = z, .vx = cosf(a) * cosf(e) * sp + g_spd * 0.6f, .vy = sinf(e) * sp + sp * 0.3f,
                       .vz = sinf(a) * cosf(e) * sp, .life = l, .max = l, .size = size * frange(0.7f, 1.3f), .grav = grav,
                       .rgb = rgb };
    }
}

static void popup(float x, float y, float z, const char *s, uint16_t col)
{
    int best = 0;
    for (int i = 0; i < MAX_POP; i++) {
        if (g_pop[i].t <= 0) {
            best = i;
            break;
        }
        if (g_pop[i].t < g_pop[best].t)
            best = i;
    }
    g_pop[best] = (pop_t){ .x = x, .y = y, .z = z, .t = 0.9f, .col = col };
    snprintf(g_pop[best].s, sizeof g_pop[best].s, "%s", s);
}

static int   g_gain;                         /* points won lately, shown under the score */
static float g_gain_t;

static int add_points(int pts)
{
    if (g_demo)
        return 0;
    int p = pts * mult() * (g_gold_t > 0 ? 2 : 1);
    g_score += p;
    if (g_gain_t <= 0)
        g_gain = 0;
    g_gain += p;
    g_gain_t = 1.2f;
    return p;
}

static void combo_up(void)
{
    int m0 = mult();
    g_combo++;
    if (g_combo > g_best_combo_run)
        g_best_combo_run = g_combo;
    if (mult() > m0 && !g_demo) {
        char b[24];
        snprintf(b, sizeof b, "COMBO X%d", mult());
        note(b, NULL, 1.2f, rgb565(0xFFE040));
    }
}

/* ── Patterns: the slope is built ahead of the rabbit in short pieces ───── */
static float lane_z(int l) { return (float)(l - 2) * 28.f; }

static void pat_carrots_line(float x, float z, int n, float step)
{
    for (int i = 0; i < n; i++)
        add_obj(O_CARROT, x + (float)i * step, 7.f, z, 0);
}

static float pattern(float x)
{
    float d = dist_m();
    float diff = clampf(d / 2500.f, 0.f, 1.f);
    /* weights: carrots, wave, rocks, log, banner, trees, ramp, slalom, boost, power, snowmen, combo */
    float w[12] = { 3.f, 2.f, 2.5f, d > 120 ? 2.f : 0, d > 220 ? 2.f : 0, d > 320 ? 2.2f : 0, d > 60 ? 1.6f : 0,
                    d > 450 ? 1.0f : 0, 1.0f, d > 150 ? 0.7f : 0, d > 380 ? 1.4f : 0, d > 1200 ? 1.5f * diff + 0.4f : 0 };
    float tot = 0;
    for (int i = 0; i < 12; i++)
        tot += w[i];
    float r = frand() * tot;
    int k = 0;
    while (k < 11 && r >= w[k])
        r -= w[k++];
    float spd = cruise();
    switch (k) {
    case 0: {                                           /* a line of carrots */
        int l = irange(0, 4);
        pat_carrots_line(x, lane_z(l), irange(5, 8), 20.f);
        return 160.f;
    }
    case 1: {                                           /* a weave */
        float z0 = frange(-25.f, 25.f), a = frange(25.f, 40.f), ph = frange(0, 6.f);
        for (int i = 0; i < 12; i++)
            add_obj(O_CARROT, x + (float)i * 18.f, 7.f, clampf(z0 + a * sinf(ph + (float)i * 0.45f), -62.f, 62.f), 0);
        return 230.f;
    }
    case 2: {                                           /* rocks, a lane of carrots between them */
        int free_l = irange(0, 4), n = irange(2, 3) + (diff > 0.5f);
        for (int i = 0; i < n; i++) {
            int l = irange(0, 4);
            if (l == free_l)
                l = (l + 2) % 5;
            add_obj(O_ROCK, x + frange(0, 50.f), 0, lane_z(l) + frange(-5.f, 5.f), 0);
        }
        pat_carrots_line(x - 20.f, lane_z(free_l), 5, 20.f);
        return 110.f;
    }
    case 3: {                                           /* a log: jump it, carrots arc over it */
        if (frand() < 0.4f - diff * 0.2f) {
            int side = frand() < 0.5f ? -1 : 1;
            add_obj(O_HLOG, x + 50.f, 0, (float)side * 34.f, 0);
            pat_carrots_line(x + 10.f, (float)-side * 40.f, 5, 20.f);
        } else {
            add_obj(O_LOG, x + 50.f, 0, 0, 0);
            float z = frange(-40.f, 40.f);
            for (int i = 0; i < 5; i++) {
                float t = (float)i / 4.f;
                add_obj(O_CARROT, x + 50.f + (t - 0.5f) * spd * 0.55f, 7.f + 14.f * sinf(t * (float)M_PI), z, 0);
            }
        }
        return 110.f;
    }
    case 4: {                                           /* a banner: duck */
        add_obj(O_BANNER, x + 40.f, 0, 0, 0);
        pat_carrots_line(x + 10.f, frange(-40.f, 40.f), 4, 20.f);
        return 90.f;
    }
    case 5: {                                           /* trees, rows with gaps */
        int rows = irange(2, 3) + (diff > 0.6f);
        for (int r2 = 0; r2 < rows; r2++) {
            float rx = x + (float)r2 * 75.f;
            int gap = irange(0, 4);
            for (int l = 0; l < 5; l++)
                if (abs(l - gap) >= 1 && frand() < 0.55f + diff * 0.25f)
                    add_obj(O_TREE, rx + frange(-6.f, 6.f), 0, lane_z(l), 0);
            add_obj(O_CARROT, rx, 7.f, lane_z(gap), 0);
            add_obj(O_CARROT, rx - 22.f, 7.f, lane_z(gap), 0);
        }
        return 75.f * (float)rows + 40.f;
    }
    case 6: {                                           /* a ski jump with balloon carrots in the air */
        float z = frange(-35.f, 35.f);
        pat_carrots_line(x - 60.f, z, 3, 20.f);
        add_obj(O_RAMP, x, 0, z, 0);
        float vy = 95.f + spd * 0.45f, g = 300.f, h0 = 11.f;
        for (int i = 0; i < 6; i++) {
            float t = 0.25f + (float)i * 0.23f;
            float y = h0 + vy * t - 0.5f * g * t * t;
            if (y < 14.f)
                break;
            add_obj(O_BALLOON, x + 44.f + spd * t, y + 8.f, z + frange(-4.f, 4.f), (uint8_t)irange(0, 5));
        }
        /* and a few higher up, for a perfect pop */
        vy += 45.f;
        float t = vy / g;
        add_obj(O_BALLOON, x + 44.f + spd * t, h0 + vy * t - 0.5f * g * t * t + 8.f, z, (uint8_t)irange(0, 5));
        return 44.f + spd * 2.2f;
    }
    case 7: {                                           /* slalom: pass between the flags */
        int n = irange(4, 5);
        float side = frand() < 0.5f ? -1.f : 1.f;
        for (int i = 0; i < n; i++) {
            add_obj(O_FLAG, x + (float)i * 85.f, 0, side * 30.f, (uint8_t)(i + 1 == n ? 100 + i : i));
            side = -side;
        }
        return (float)n * 85.f + 20.f;
    }
    case 8: {                                           /* a boost pad and carrots after it */
        float z = lane_z(irange(0, 4));
        add_obj(O_BOOST, x, 0, z, 0);
        pat_carrots_line(x + 60.f, z, 5, 24.f);
        return 180.f;
    }
    case 9: {                                           /* a power-up */
        int kind = frand() < 0.4f ? P_MAGNET : frand() < 0.55f ? P_SHIELD : P_GOLD;
        int l = irange(0, 4);
        add_obj(O_PWR, x + 20.f, 9.f, lane_z(l), (uint8_t)kind);
        if (diff > 0.2f)
            add_obj(O_ROCK, x - 25.f, 0, lane_z(l), 0);
        return 70.f;
    }
    case 10: {                                          /* snowmen */
        int n = irange(2, 3), free_l = irange(0, 4);
        for (int i = 0; i < n; i++) {
            int l = irange(0, 4);
            if (l == free_l)
                l = (l + 1 + irange(0, 3)) % 5;
            add_obj(O_SNOWMAN, x + (float)i * 35.f, 0, lane_z(l), 0);
        }
        pat_carrots_line(x, lane_z(free_l), 4, 25.f);
        return 50.f + (float)n * 35.f;
    }
    default: {                                          /* jump, then duck, then rocks */
        add_obj(O_LOG, x, 0, 0, 0);
        add_obj(O_BANNER, x + spd * 0.9f + 20.f, 0, 0, 0);
        float z = frange(-40.f, 40.f);
        pat_carrots_line(x + spd * 0.9f + 50.f, z, 4, 20.f);
        return spd * 0.9f + 150.f;
    }
    }
}

static void spawn_ahead(void)
{
    float ahead = g_fast ? 800.f : 1000.f;
    while (g_next_x < g_px + ahead) {
        float len = pattern(g_next_x);
        float gap = fmaxf(35.f, 110.f - dist_m() * 0.025f) * frange(0.8f, 1.3f);
        g_next_x += len + gap;
    }
}

/* ── A new run ─────────────────────────────────────────────────────────── */
static void new_run(bool demo, float start_m)
{
    g_demo = demo;
    memset(g_obj, 0, sizeof g_obj);
    memset(g_part, 0, sizeof g_part);
    memset(g_pop, 0, sizeof g_pop);
    g_px = g_prev_px = start_m * UNITS_M;
    g_py = g_vy = g_vz = g_pz = 0;
    g_spd = demo ? cruise() : 0;
    g_air = g_duck = g_on_ramp = g_pop_ready = false;
    g_air_t = g_crash_t = g_boost_t = g_land_t = g_duck_k = 0;
    g_invuln_t = 0;
    g_trick = 0;
    g_spin = g_flip = 0;
    g_jump_buf = 0;
    g_gap = 200.f;
    g_next_x = g_px + 260.f;
    g_score = g_carrots = g_combo = g_best_combo_run = g_tricks_run = 0;
    g_gain = 0;
    g_gain_t = 0;
    g_magnet_t = g_shield_t = g_gold_t = 0;
    g_shield = false;
    g_gate_run = 0;
    g_gate_next = 0;
    g_msg_t = 0;
    g_new_best = false;
    g_hint_mask = 0;
    g_hint_t = 0;
    g_stage = (int)(start_m / STAGE_M);
    g_state = demo ? ST_TITLE : ST_COUNT;
    g_state_t = 0;
    spawn_ahead();
}

/* ── Records and settings ──────────────────────────────────────────────── */
#define DATA_DIR "/sd/data/gil.carrotpeak"
#define REC_PATH DATA_DIR "/records.txt"
#define SET_PATH DATA_DIR "/settings.txt"

static void records_io(bool save)
{
    if (save) {
        mkdir("/sd/data", 0777);
        mkdir(DATA_DIR, 0777);
        FILE *f = fopen(REC_PATH, "w");
        if (!f)
            return;
        fprintf(f, "best=%d\ndist=%d\ncarrots=%d\ncombo=%d\n", g_best_score, g_best_dist, g_total_carrots, g_best_combo);
        fclose(f);
    } else {
        FILE *f = fopen(REC_PATH, "r");
        if (!f)
            return;
        char line[64];
        int v;
        while (fgets(line, sizeof line, f)) {
            if (sscanf(line, "best=%d", &v) == 1 && v >= 0) g_best_score = v;
            else if (sscanf(line, "dist=%d", &v) == 1 && v >= 0) g_best_dist = v;
            else if (sscanf(line, "carrots=%d", &v) == 1 && v >= 0) g_total_carrots = v;
            else if (sscanf(line, "combo=%d", &v) == 1 && v >= 0) g_best_combo = v;
        }
        fclose(f);
    }
}

static void settings_io(bool save)
{
    if (save) {
        mkdir("/sd/data", 0777);
        mkdir(DATA_DIR, 0777);
        FILE *f = fopen(SET_PATH, "w");
        if (f) {
            fprintf(f, "quality=%d\ndither=%d\nsound=%d\n", g_fast_set ? 1 : 0, g_dither_set ? 1 : 0, g_sound_on ? 1 : 0);
            fclose(f);
        }
    } else {
        FILE *f = fopen(SET_PATH, "r");
        if (f) {
            char line[64];
            int v;
            while (fgets(line, sizeof line, f)) {
                if (sscanf(line, "quality=%d", &v) == 1) g_fast_set = v != 0;
                else if (sscanf(line, "dither=%d", &v) == 1) g_dither_set = v != 0;
                else if (sscanf(line, "sound=%d", &v) == 1) g_sound_on = v != 0;
            }
            fclose(f);
        }
        g_fast = g_fast_set;
        g_dither = g_dither_set;
    }
}

static void end_run(void)
{
    g_state = ST_OVER;
    g_state_t = 0;
    g_shake = 1.f;
    if (g_demo)
        return;
    snd_over();
    int dist = (int)dist_m();
    if (!g_auto) {
        if (g_score > g_best_score) {
            g_best_score = g_score;
            g_new_best = true;
        }
        if (dist > g_best_dist)
            g_best_dist = dist;
        if (g_best_combo_run > g_best_combo)
            g_best_combo = g_best_combo_run;
        g_total_carrots += g_carrots;
        records_io(true);
    }
    papp_log("carrotpeak: run over, %d m, score %d, carrots %d, tricks %d, best combo %d\n", dist, g_score, g_carrots,
             g_tricks_run, g_best_combo_run);
}

/* ── Input ─────────────────────────────────────────────────────────────── */
typedef struct {
    float steer;              /* -1..1 */
    bool  jump, duck, spin, flip;
    bool  pause, go, tap;
} ctrl_t;

/* ── The computer skier (title screen, `auto`) ─────────────────────────── */
static void ai_control(ctrl_t *c)
{
    float best = 1e9f, bz = g_pz;
    for (float z = -64.f; z <= 64.f; z += 8.f) {
        float cost = fabsf(z - g_pz) * 0.015f;
        for (int i = 0; i < MAX_OBJ; i++) {
            const obj_t *o = &g_obj[i];
            if (!o->on || o->hit)
                continue;
            float dx = o->x - g_px, dz = fabsf(o->z - z);
            if (dx < -6.f || dx > 260.f)
                continue;
            float near = 1.f / (dx + 25.f);
            switch (o->type) {
            case O_TREE: case O_SNOWMAN:
                if (dz < 17.f) cost += 900.f * near;
                break;
            case O_ROCK:
                if (dz < 15.f) cost += 120.f * near;
                break;
            case O_HLOG:
                if (fabsf(o->z - z) < 54.f) cost += 100.f * near;
                break;
            case O_CARROT:
                if (dz < 8.f && dx > 0) cost -= 30.f * near;
                break;
            case O_BALLOON:
                if (dz < 10.f && dx > 0) cost -= 15.f * near;
                break;
            case O_RAMP:
                if (dz < 12.f && dx > 0) cost -= 120.f * near;
                break;
            case O_BOOST: case O_PWR:
                if (dz < 9.f && dx > 0) cost -= 50.f * near;
                break;
            case O_FLAG:
                /* between the flag and the middle */
                if (dx > 0 && fabsf(z - o->z * 0.47f) < 9.f) cost -= 70.f * near;
                break;
            }
        }
        if (cost < best) {
            best = cost;
            bz = z;
        }
    }
    c->steer = clampf((bz - g_pz) / 14.f, -1.f, 1.f);
    if (g_crash_t > 0)
        return;
    bool banner_near = false;
    for (int i = 0; i < MAX_OBJ; i++) {
        const obj_t *o = &g_obj[i];
        if (!o->on || o->hit)
            continue;
        float dx = o->x - g_px;
        if (dx < -4.f || dx > 120.f)
            continue;
        if (o->type == O_BANNER && dx < 75.f) {
            banner_near = true;
            c->duck = true;
        }
        bool on_path = (o->type == O_ROCK && fabsf(o->z - g_pz) < 13.f) || o->type == O_LOG ||
                       (o->type == O_HLOG && fabsf(o->z - g_pz) < 53.f);
        if (on_path && !g_air && dx < g_spd * 0.2f + 8.f && dx > 0)
            c->jump = true;
    }
    if (banner_near)
        c->jump = false;
    if (g_on_ramp && g_pop_ready)
        c->jump = true;
    if (g_air && g_trick == 0) {
        float g = 300.f, t = (g_vy + sqrtf(fmaxf(0.f, g_vy * g_vy + 2.f * g * g_py))) / g;
        if (t > 0.72f) {
            if (rand() & 1)
                c->spin = true;
            else
                c->flip = true;
        }
    }
}

/* ── Update ────────────────────────────────────────────────────────────── */
static float ramp_h(float u) { float t = clampf(u / 44.f, 0, 1); return 11.f * t * t * (1.4f - 0.4f * t); }

static void crash(const char *why)
{
    if (g_shield) {
        g_shield = false;
        g_invuln_t = 0.8f;
        g_shake = fmaxf(g_shake, 0.4f);
        snd_smash();
        burst(g_px + 6.f, g_py + 10.f, g_pz, 14, 0x60E0FF, 50.f, 2.0f, 120.f);
        note("SHIELD", NULL, 1.0f, rgb565(0x60E0FF));
        return;
    }
    g_crash_t = 0.8f;
    g_spd *= 0.4f;
    g_vz *= 0.2f;
    g_trick = 0;
    g_combo = 0;
    g_gate_run = 0;
    g_shake = fmaxf(g_shake, 0.8f);
    g_flash = 0.6f;
    snd_crash();
    burst(g_px, g_py + 6.f, g_pz, 18, 0xFFFFFF, 60.f, 2.4f, 140.f);
    if (!g_demo)
        note(why, NULL, 1.2f, rgb565(0xFF5040));
}

static void collect(obj_t *o)
{
    o->on = false;
    char b[20];
    int p = 0;
    switch (o->type) {
    case O_CARROT:
        g_carrots++;
        combo_up();
        p = add_points(10);
        snd_carrot(g_combo);
        g_gap = fminf(g_gap + 3.f, 300.f);
        burst(o->x, o->y, o->z, 5, 0xFF9A20, 30.f, 1.2f, 60.f);
        break;
    case O_BALLOON:
        g_carrots++;
        combo_up();
        p = add_points(25);
        snd_balloon();
        snd_carrot(g_combo);
        g_gap = fminf(g_gap + 6.f, 300.f);
        burst(o->x, o->y + 22.f, o->z, 10, 0xFF60A0 ^ ((uint32_t)o->sub * 0x305020u), 45.f, 1.4f, 40.f);
        break;
    case O_PWR:
        snd_power();
        if (o->sub == P_MAGNET) {
            g_magnet_t = 10.f;
            note("MAGNET", "CARROTS COME TO YOU", 1.6f, rgb565(0xFF4040));
        } else if (o->sub == P_SHIELD) {
            g_shield = true;
            note("SHIELD", "ONE FREE CRASH", 1.6f, rgb565(0x60E0FF));
        } else {
            g_gold_t = 12.f;
            note("GOLDEN CARROT", "DOUBLE POINTS", 1.6f, rgb565(0xFFD040));
        }
        burst(o->x, o->y, o->z, 14, o->sub == P_MAGNET ? 0xFF4040 : o->sub == P_SHIELD ? 0x60E0FF : 0xFFD040, 60.f, 1.6f, 30.f);
        combo_up();
        p = add_points(50);
        break;
    }
    if (p > 0 && o->type != O_CARROT) {
        snprintf(b, sizeof b, "+%d", p);
        popup(o->x, o->y + 6.f, o->z, b, o->type == O_BALLOON ? rgb565(0xFFB0E0) : rgb565(0xFFC040));
    }
}

static void land(void)
{
    g_air = false;
    g_vy = 0;
    g_land_t = 0.25f;
    g_ear_v -= 220.f;
    if (g_trick) {
        if (g_trick_k < 0.75f) {
            g_spin = g_flip = 0;
            crash("WIPEOUT");
            g_air_tricks = 0;
            g_air_t = 0;
            return;
        }
        g_air_tricks++;
        g_air_pts += g_trick == 1 ? 100 : 150;
        g_trick = 0;
    }
    g_spin = g_flip = 0;
    snd_land();
    burst(g_px, 1.f, g_pz, g_air_t > 0.9f ? 12 : 6, 0xFFFFFF, 40.f, 1.6f, 160.f);
    if (g_air_tricks > 0) {
        int pts = g_air_pts * (g_air_tricks > 1 ? g_air_tricks : 1);
        for (int i = 0; i < g_air_tricks; i++)
            combo_up();
        g_tricks_run += g_air_tricks;
        int p = add_points(pts);
        char b[24];
        snprintf(b, sizeof b, "+%d", p);
        if (!g_demo)
            note(g_air_name, b, 1.4f, rgb565(0x80FF80));
        snd_tricks_ok();
        g_boost_t = fmaxf(g_boost_t, 0.5f + 0.3f * (float)g_air_tricks);
        g_gap = fminf(g_gap + 14.f * (float)g_air_tricks, 300.f);
    } else if (g_air_t > 1.0f) {
        int p = add_points(50);
        char b[28];
        snprintf(b, sizeof b, "BIG AIR +%d", p);
        if (!g_demo)
            popup(g_px + 20.f, 20.f, g_pz, b, rgb565(0xA0E0FF));
    }
    g_air_tricks = 0;
    g_air_pts = 0;
    g_air_t = 0;
}

static void start_trick(int kind)
{
    if (!g_air || g_trick || g_crash_t > 0)
        return;
    g_trick = kind;
    g_trick_k = 0;
    snd_trick();
    const char *nm = kind == 1 ? "SPIN" : "FLIP";
    int n = g_air_tricks + 1;
    if (n == 1)
        snprintf(g_air_name, sizeof g_air_name, "%s", nm);
    else
        snprintf(g_air_name, sizeof g_air_name, "%s %s", n == 2 ? "DOUBLE" : n == 3 ? "TRIPLE" : "MEGA", nm);
}

static void show_hint(int bit, const char *s)
{
    if (g_demo || (g_hint_mask & bit) || dist_m() > 1500.f)
        return;
    g_hint_mask |= bit;
    g_hint = s;
    g_hint_t = 2.2f;
}

static void update_run(const ctrl_t *in, float dt)
{
    float cr = cruise();
    bool can_act = g_crash_t <= 0;

    /* speed */
    float target = cr * (g_duck && !g_air ? 1.10f : 1.f) * (g_boost_t > 0 ? 1.45f : 1.f);
    if (g_crash_t > 0)
        target = cr * 0.4f;
    if (!g_air)
        g_spd = approach(g_spd, target, (g_spd < target ? cr * 0.8f : 90.f) * dt);
    g_boost_t = fmaxf(0.f, g_boost_t - dt);

    /* steering */
    float steer = can_act ? in->steer : 0.f;
    float vmax = (90.f + g_spd * 0.3f) * (g_duck ? 0.65f : 1.f) * (g_air ? 0.55f : 1.f);
    g_vz = approach(g_vz, steer * vmax, (g_air ? 250.f : 520.f) * dt);
    g_pz += g_vz * dt;
    if (fabsf(g_pz) > EDGE_Z) {
        g_pz = copysignf(EDGE_Z, g_pz);
        g_vz = 0;
    }
    g_steer_vis += (steer - g_steer_vis) * fminf(1.f, dt * 8.f);

    /* duck */
    g_duck = can_act && in->duck && !g_air;
    g_duck_k = approach(g_duck_k, g_duck ? 1.f : 0.f, dt * 7.f);

    /* forward */
    g_prev_px = g_px;
    g_px += g_spd * dt;

    /* the ramp under the rabbit, if any */
    float ground = 0;
    bool on_ramp = false;
    obj_t *ramp = NULL;
    for (int i = 0; i < MAX_OBJ; i++) {
        obj_t *o = &g_obj[i];
        if (o->on && o->type == O_RAMP && fabsf(o->z - g_pz) < 20.f && g_px >= o->x && g_px < o->x + 44.f) {
            ground = ramp_h(g_px - o->x);
            on_ramp = true;
            ramp = o;
        }
    }
    g_pop_ready = on_ramp && ramp && g_px > ramp->x + 30.f;

    /* jumping */
    if (in->jump)
        g_jump_buf = 6;
    else if (g_jump_buf > 0)
        g_jump_buf--;
    if (g_air) {
        g_air_t += dt;
        g_vy -= 300.f * dt;
        g_py += g_vy * dt;
        if (in->spin)
            start_trick(1);
        if (in->flip)
            start_trick(2);
        if (g_py <= ground && g_vy < 0) {
            g_py = ground;
            land();
        }
    } else {
        if (g_on_ramp && !on_ramp && g_py > 2.f) {
            /* off the lip: big air */
            float vy = 95.f + g_spd * 0.45f;
            bool pop = g_jump_buf > 0;
            if (pop) {
                vy += 45.f;
                if (!g_demo)
                    note("PERFECT POP", NULL, 1.0f, rgb565(0x80E0FF));
                popup(g_px, 30.f, g_pz, "+50", rgb565(0x80E0FF));
                add_points(50);
                g_jump_buf = 0;
            }
            g_air = true;
            g_vy = vy;
            g_air_t = 0;
            snd_jump();
            burst(g_px, g_py, g_pz, 8, 0xFFFFFF, 40.f, 1.4f, 150.f);
        } else if (g_jump_buf > 0 && can_act && !(on_ramp && g_pop_ready)) {
            g_air = true;
            g_vy = 100.f;
            g_air_t = 0;
            g_jump_buf = 0;
            g_ear_v += 150.f;
            snd_jump();
        } else {
            g_py = ground;
        }
    }
    g_on_ramp = on_ramp && !g_air;

    /* trick animation */
    if (g_trick) {
        g_trick_k += dt / (g_trick == 1 ? 0.5f : 0.6f);
        if (g_trick == 1)
            g_spin = g_trick_k * 360.f;
        else
            g_flip = g_trick_k * 360.f;
        if (g_trick_k >= 1.f) {
            g_air_tricks++;
            g_air_pts += g_trick == 1 ? 100 : 150;
            g_trick = 0;
            g_spin = g_flip = 0;
        }
    }

    /* timers */
    g_land_t = fmaxf(0.f, g_land_t - dt);
    if (g_crash_t > 0) {
        g_crash_t -= dt;
        if (g_crash_t <= 0)
            g_invuln_t = 1.2f;
    }
    g_invuln_t = fmaxf(0.f, g_invuln_t - dt);
    g_magnet_t = fmaxf(0.f, g_magnet_t - dt);
    g_gold_t = fmaxf(0.f, g_gold_t - dt);
    /* ears: a spring, pushed by the wind, jumps and landings */
    g_ear_v += (-g_ear_wob * 90.f - g_ear_v * 7.f) * dt;
    g_ear_wob += g_ear_v * dt * 0.02f;

    /* objects: pick up, hit, pass */
    float body_y = g_py + (g_duck ? 6.f : 11.f), height = g_duck_k > 0.5f ? 12.f : 22.f;
    for (int i = 0; i < MAX_OBJ; i++) {
        obj_t *o = &g_obj[i];
        if (!o->on)
            continue;
        o->t += dt;
        float dx = o->x - g_px, dz = o->z - g_pz;
        if (o->x < g_px - 160.f) {
            o->on = false;
            continue;
        }
        if (dx > 300.f)
            continue;
        /* the magnet pulls carrots in */
        if (g_magnet_t > 0 && (o->type == O_CARROT || o->type == O_BALLOON) && dx < 90.f && dx > -20.f &&
            fabsf(dz) < 90.f) {
            float ty = o->type == O_BALLOON ? body_y : body_y;
            float d[3] = { g_px + 4.f - o->x, ty - o->y, g_pz - o->z };
            float l = sqrtf(d[0] * d[0] + d[1] * d[1] + d[2] * d[2]) + 1e-3f, k = fminf(1.f, (260.f + g_spd) * dt / l);
            o->x += d[0] * k + g_spd * dt;
            o->y += d[1] * k;
            o->z += d[2] * k;
            dx = o->x - g_px;
            dz = o->z - g_pz;
        }
        bool crossing = o->x >= g_prev_px - 8.f && o->x <= g_px + 8.f;
        switch (o->type) {
        case O_CARROT:
        case O_BALLOON:
        case O_PWR:
            if (fabsf(dx) < 10.f && fabsf(dz) < 11.f && fabsf(o->y - body_y) < (o->type == O_BALLOON ? 18.f : 14.f))
                collect(o);
            break;
        case O_ROCK:
            if (dx < 140.f && dx > 0 && fabsf(dz) < 14.f)
                show_hint(1, "PRESS A TO JUMP");
            if (!o->hit && crossing && fabsf(dz) < 12.f && g_py < 8.f && g_invuln_t <= 0 && g_crash_t <= 0) {
                o->hit = true;
                if (g_shield) {
                    o->on = false;
                    burst(o->x, 5.f, o->z, 10, 0x8A909A, 50.f, 2.f, 150.f);
                }
                crash("OUCH");
            }
            break;
        case O_LOG:
        case O_HLOG:
            if (dx < 160.f && dx > 0)
                show_hint(1, "PRESS A TO JUMP");
            if (!o->hit && crossing && (o->type == O_LOG || fabsf(dz) < 51.f) && g_py < 7.5f && g_invuln_t <= 0 &&
                g_crash_t <= 0) {
                o->hit = true;
                crash("TIMBER");
            }
            break;
        case O_BANNER:
            if (dx < 170.f && dx > 0)
                show_hint(2, "HOLD B TO DUCK");
            if (!o->hit && crossing && g_py + height > 13.5f && g_invuln_t <= 0 && g_crash_t <= 0) {
                o->hit = true;
                crash("DUCK NEXT TIME");
            }
            break;
        case O_TREE:
            if (!o->hit && crossing && fabsf(dz) < 10.5f && g_py < 44.f && g_invuln_t <= 0 && g_crash_t <= 0) {
                o->hit = true;
                crash("TREE HUGGER");
            }
            break;
        case O_SNOWMAN:
            if (!o->hit && crossing && fabsf(dz) < 11.5f && g_py < 30.f && g_invuln_t <= 0 && g_crash_t <= 0) {
                o->hit = true;
                o->on = false;
                burst(o->x, 15.f, o->z, 20, 0xFFFFFF, 60.f, 2.6f, 150.f);
                crash("SNOWMAN SMASH");
            }
            break;
        case O_RAMP:
            if (dx < 180.f && dx > 0 && fabsf(dz) < 30.f)
                show_hint(4, "JUMP AT THE LIP FOR A POP");
            break;
        case O_BOOST:
            if (!o->hit && crossing && fabsf(dz) < 13.f && !g_air) {
                o->hit = true;
                g_boost_t = 1.6f;
                g_gap = fminf(g_gap + 12.f, 300.f);
                snd_boost();
                if (!g_demo)
                    popup(o->x, 14.f, o->z, "BOOST", rgb565(0x40E8FF));
            }
            break;
        case O_FLAG:
            if (!o->hit && crossing) {
                o->hit = true;
                /* pass between the flag and the piste's middle */
                bool ok = (o->z > 0) ? (g_pz < o->z && g_pz > o->z - 34.f) : (g_pz > o->z && g_pz < o->z + 34.f);
                if (ok) {
                    g_gate_run++;
                    combo_up();
                    int p = add_points(40);
                    char b[20];
                    snprintf(b, sizeof b, "GATE +%d", p);
                    popup(o->x, 26.f, o->z, b, rgb565(0x80C0FF));
                    snd_gate();
                    if (o->sub >= 100 && g_gate_run >= o->sub - 100 + 1) {
                        int q = add_points(250);
                        snprintf(b, sizeof b, "+%d", q);
                        if (!g_demo)
                            note("CLEAN SLALOM", b, 1.5f, rgb565(0x80C0FF));
                        snd_tricks_ok();
                    }
                } else
                    g_gate_run = 0;
                if (o->sub >= 100)
                    g_gate_run = 0;
            }
            break;
        }
    }

    /* the avalanche */
    /* from about 300 m the avalanche is a little faster than the slope's pace: carrots, boosts
     * and tricks keep it back */
    float aval = cr * (1.f + 0.05f * clampf((dist_m() - 300.f) / 2500.f, 0.f, 1.f));
    if (g_state == ST_RUN) {
        g_gap += (g_spd - aval) * dt;
        if (g_gap > 300.f)
            g_gap = 300.f;
        if (g_gap < 70.f) {
            g_rumble_t -= dt;
            if (g_rumble_t <= 0) {
                snd_rumble(1.f - g_gap / 70.f);
                g_rumble_t = 0.45f;
                g_shake = fmaxf(g_shake, 0.25f * (1.f - g_gap / 70.f));
            }
        }
        if (g_gap <= 0 && !g_demo) {
            g_gap = 0;
            end_run();
        }
        if (g_demo && g_gap < 60.f)
            g_gap = 60.f;
    }

    /* distance points and stages */
    if (!g_demo && g_state == ST_RUN) {
        static float acc;
        acc += (g_px - g_prev_px) / UNITS_M;
        while (acc >= 1.f) {
            acc -= 1.f;
            g_score += g_gold_t > 0 ? 2 : 1;
        }
    }
    int st = (int)(dist_m() / STAGE_M);
    if (st != g_stage) {
        g_stage = st;
        if (!g_demo) {
            char b[24];
            snprintf(b, sizeof b, "STAGE %d", st + 1);
            note(b, k_stage[st % NSTAGE].name, 2.5f, 0xFFFF);
            snd_stage();
        }
    }

    /* ski spray while carving or tucking */
    if (!g_air && g_crash_t <= 0 && (fabsf(g_vz) > 60.f || g_boost_t > 0) && frand() < 0.5f)
        burst(g_px - 8.f, 1.f, g_pz - copysignf(4.f, g_vz), 1, 0xFFFFFF, 18.f, 1.0f, 120.f);

    spawn_ahead();
}

static void update_fx(float dt)
{
    for (int i = 0; i < MAX_PART; i++) {
        part_t *p = &g_part[i];
        if (p->life <= 0)
            continue;
        p->life -= dt;
        p->vy -= p->grav * dt;
        p->x += p->vx * dt;
        p->y += p->vy * dt;
        p->z += p->vz * dt;
        if (p->y < 0.5f) {
            p->y = 0.5f;
            p->vy *= -0.3f;
            p->vx *= 0.7f;
        }
    }
    for (int i = 0; i < MAX_POP; i++)
        if (g_pop[i].t > 0) {
            g_pop[i].t -= dt;
            g_pop[i].y += 26.f * dt;
            g_pop[i].x += g_spd * dt;
        }
    g_shake = fmaxf(0.f, g_shake - dt * 1.8f);
    g_flash = fmaxf(0.f, g_flash - dt * 2.5f);
    if (g_msg_t > 0)
        g_msg_t -= dt;
    if (g_hint_t > 0)
        g_hint_t -= dt;
    if (g_gain_t > 0)
        g_gain_t -= dt;
}

static void update(const ctrl_t *in, float dt)
{
    g_time += dt;
    g_state_t += dt;
    switch (g_state) {
    case ST_TITLE:
        update_run(in, dt);
        break;
    case ST_COUNT: {
        int before = (int)(g_state_t - dt), now = (int)g_state_t;
        if (now != before || g_state_t <= dt)
            snd_count(now >= 3);
        if (g_state_t >= 3.f) {
            g_state = ST_RUN;
            g_state_t = 0;
            g_spd = cruise() * 0.6f;
            note("GO", "OUTRUN THE AVALANCHE", 1.6f, rgb565(0x80FF80));
            sfx(80, 30, 1600, WAVE_NOISE, 0.35f);
            g_shake = 0.6f;
        }
        g_steer_vis += (in->steer - g_steer_vis) * fminf(1.f, dt * 8.f);
        break;
    }
    case ST_RUN:
        update_run(in, dt);
        break;
    case ST_OVER:
        /* the avalanche rolls over: everything slows */
        g_spd = approach(g_spd, 0, 160.f * dt);
        g_px += g_spd * dt;
        g_gap -= (cruise() - g_spd) * dt;   /* the snowball rolls on, with the rabbit in it */
        break;
    }
    update_fx(dt);
}

/* ── Camera ────────────────────────────────────────────────────────────── */
#define FOCAL 236.f
static float g_cam_p[3], g_cam_h, g_cam_pitch;
static float g_cf[3], g_cr[3], g_cu[3];

static void update_camera(void)
{
    float title = g_state == ST_TITLE ? 1.f : 0.f;
    float back = 84.f + title * 14.f, hy = 38.f + title * 4.f;
    float cz = g_pz * 0.72f;
    g_cam_p[0] = g_px - back;
    g_cam_p[1] = hy + g_py * 0.55f;
    g_cam_p[2] = cz;
    if (g_state == ST_COUNT) {
        /* swing round from the front to behind during the countdown */
        float k = clampf(g_state_t / 2.6f, 0, 1);
        k = k * k * (3.f - 2.f * k);
        float a = (1.f - k) * 160.f * RAD;
        g_cam_p[0] = g_px - back * cosf(a);
        g_cam_p[2] = cz - back * sinf(a) * 0.8f;
        g_cam_p[1] = hy - (1.f - k) * 16.f;
    }
    if (g_shake > 0) {
        float k = g_shake * g_shake;
        g_cam_p[1] += frange(-1.f, 1.f) * 2.5f * k;
        g_cam_p[2] += frange(-1.f, 1.f) * 2.5f * k;
    }
    float t[3] = { g_px + 60.f, g_py * 0.6f + 10.f, g_pz * 0.9f };
    if (g_state == ST_COUNT)
        t[0] = g_px + 60.f * clampf(g_state_t / 2.6f, 0, 1), t[1] = 10.f;
    float d[3] = { t[0] - g_cam_p[0], t[1] - g_cam_p[1], t[2] - g_cam_p[2] };
    g_cam_h = atan2f(d[2], d[0]) * DEG;
    g_cam_pitch = atan2f(d[1], sqrtf(d[0] * d[0] + d[2] * d[2])) * DEG;
    float h = g_cam_h * RAD, p = g_cam_pitch * RAD;
    g_cf[0] = cosf(p) * cosf(h);
    g_cf[1] = sinf(p);
    g_cf[2] = cosf(p) * sinf(h);
    g_cr[0] = -sinf(h);
    g_cr[1] = 0;
    g_cr[2] = cosf(h);
    g_cu[0] = g_cr[1] * g_cf[2] - g_cr[2] * g_cf[1];
    g_cu[1] = g_cr[2] * g_cf[0] - g_cr[0] * g_cf[2];
    g_cu[2] = g_cr[0] * g_cf[1] - g_cr[1] * g_cf[0];
}

static bool project(float x, float y, float z, float *sx, float *sy)
{
    float d[3] = { x - g_cam_p[0], y - g_cam_p[1], z - g_cam_p[2] };
    float f = d[0] * g_cf[0] + d[1] * g_cf[1] + d[2] * g_cf[2];
    if (f < 1.f)
        return false;
    *sx = (float)W * 0.5f + FOCAL * (d[0] * g_cr[0] + d[1] * g_cr[1] + d[2] * g_cr[2]) / f;
    *sy = (float)H * 0.5f - FOCAL * (d[0] * g_cu[0] + d[1] * g_cu[1] + d[2] * g_cu[2]) / f;
    return true;
}

/* ── Background: sky, sun or stars, mountains with snow caps, haze below ── */
#define SKYN 1024
static uint8_t  s_mtn[SKYN], s_mtn2[SKYN];
static uint16_t s_sky_tab[256];
static uint16_t s_col[W];
static int      s_hz;
static uint16_t s_c_mtn, s_c_cap, s_c_mtn2, s_c_haze;
static bool     s_stars;
static int      s_bg_stage = -1;

static int stage_i(void) { return (g_stage < 0 ? 0 : g_stage) % NSTAGE; }

static void background_frame(void)
{
    int si = stage_i();
    if (s_bg_stage != si) {
        const stage_t *s = &k_stage[si];
        s_bg_stage = si;
        for (int up = 0; up < 256; up++)
            s_sky_tab[up] = rgb565(mix_rgb(s->sky_hz, s->sky_top, powf((float)up / 150.f, 0.75f)));
        s_c_mtn = rgb565(s->mtn);
        s_c_cap = rgb565(s->mtn_snow);
        s_c_mtn2 = rgb565(mix_rgb(s->mtn, s->sky_hz, 0.5f));
        s_c_haze = rgb565(s->haze);
        s_stars = s->stars;
        static bool made;
        if (!made) {
            made = true;
            for (int i = 0; i < SKYN; i++) {
                float a = (float)i * (2.f * (float)M_PI / SKYN);
                float h = 22.f + 12.f * sinf(a * 3.f + 0.4f) + 8.f * fabsf(sinf(a * 7.f + 1.1f)) + 4.f * sinf(a * 17.f + 2.f) +
                          2.f * sinf(a * 41.f);
                s_mtn[i] = (uint8_t)clampf(h, 2.f, 60.f);
                float h2 = 34.f + 14.f * fabsf(sinf(a * 5.f + 2.2f)) + 6.f * sinf(a * 13.f) + 3.f * sinf(a * 29.f + 0.5f);
                s_mtn2[i] = (uint8_t)clampf(h2, 2.f, 70.f);
            }
        }
    }
    s_hz = (int)floorf((float)H * 0.5f + FOCAL * tanf(g_cam_pitch * RAD) + 0.5f);
    for (int x = 0; x < W; x++) {
        float a = g_cam_h + atanf(((float)x + 0.5f - W * 0.5f) / FOCAL) * DEG;
        int i = (int)floorf(a * (SKYN / 360.f) * 3.f) % SKYN;
        if (i < 0)
            i += SKYN;
        s_col[x] = (uint16_t)i;
    }
}

static void bg_row(uint16_t *row, int y, int w, void *ctx)
{
    (void)ctx;
    int up = s_hz - y;
    if (up <= 0) {
        for (int x = 0; x < w; x++)
            row[x] = s_c_haze;
        return;
    }
    uint16_t sky = s_sky_tab[up < 256 ? up : 255];
    for (int x = 0; x < w; x++) {
        int i = s_col[x * W / w];
        int h1 = s_mtn[i], h2 = s_mtn2[(i + 300) & (SKYN - 1)];
        if (up <= h1) {
            row[x] = up > h1 - 4 - (i & 3) && h1 > 26 ? s_c_cap : s_c_mtn;
            continue;
        }
        if (up <= h2) {
            row[x] = up > h2 - 6 ? s_c_cap : s_c_mtn2;
            continue;
        }
        if (s_stars) {
            uint32_t hsh = (uint32_t)i * 73856093u ^ (uint32_t)up * 19349663u;
            hsh ^= hsh >> 13;
            hsh *= 0x5bd1e995u;
            hsh ^= hsh >> 15;
            if ((hsh & 1023u) < 4u) {
                int b = 150 + (int)((hsh >> 12) & 105);
                row[x] = PAPP_RGB565(b, b, 255);
                continue;
            }
        }
        row[x] = sky;
    }
}

/* ── Drawing ───────────────────────────────────────────────────────────── */
static int g_frame;
static const uint32_t k_balloon[] = { 0xFF3040, 0xFFD020, 0xFF60C0, 0x30C0FF, 0xA060FF, 0x40E060 };

static void draw_obj(e3d_t *e, const e3d_mesh *mesh, const e3d_mat *m, int32_t rgb, uint32_t flags)
{
    if (!mesh)
        return;
    e3d_object o;
    e3d_object_init(&o, mesh);
    o.m = *m;
    o.color = rgb;
    o.flags = flags;
    e3d_draw(e, &o);
}

static void draw_ears(e3d_t *e, const e3d_mat *head, float back)
{
    for (int s = -1; s <= 1; s += 2) {
        float flop = 10.f + (s > 0 ? g_steer_vis : -g_steer_vis) * 6.f;
        e3d_mat ear = mmul(mmul(mmul(*head, m_trans(-0.8f, 8.f, (float)s * 2.2f)), m_rx((float)s * flop)), m_rz(-back));
        draw_obj(e, m_ear, &ear, -1, 0);
    }
}

static void draw_rabbit(e3d_t *e)
{
    bool blink = g_invuln_t > 0 && ((g_frame >> 2) & 1);
    if (blink || (g_state == ST_OVER && g_gap < 0))
        return;
    float yaw = atan2f(g_vz, fmaxf(g_spd, 30.f)) * DEG * 0.8f;
    float roll = g_vz * 0.16f;
    float pitch = 0;
    float bob = g_air ? 0.f : 0.4f * sinf(g_time * 11.f) * fminf(1.f, g_spd / 80.f);
    if (g_state == ST_COUNT)
        yaw = 0, roll = 0;
    if (g_on_ramp)
        pitch = 16.f;
    if (g_air)
        pitch = clampf(g_vy * 0.08f, -12.f, 14.f);
    float spin = g_spin, flip = g_flip;
    if (g_crash_t > 0) {
        float k = 1.f - g_crash_t / 0.8f;
        roll += k * 720.f;
        bob += 6.f * sinf(k * (float)M_PI);
    }
    e3d_mat root = mmul(mmul(mmul(m_trans(g_px, g_py + bob, g_pz), m_ry(yaw + spin)), m_rz(pitch + flip)), m_rx(roll));
    uint32_t fl = 0;
    draw_obj(e, m_skis, &root, -1, fl);
    float duck = g_duck_k, land = g_land_t * 4.f;
    float hip = 11.5f - 5.f * duck - land * 1.5f;
    float lean = 8.f + 42.f * duck + land * 10.f + (g_boost_t > 0 ? 8.f : 0.f);
    e3d_mat body = mmul(mmul(root, m_trans(0, hip, 0)), m_rz(-lean));
    draw_obj(e, m_body, &body, g_gold_t > 0 && ((g_frame >> 3) & 1) ? 0xFFD040 : -1, fl);
    e3d_mat head = mmul(mmul(body, m_trans(0.5f, 11.5f, 0)), m_rz(lean * 0.7f - g_steer_vis * 3.f));
    draw_obj(e, m_head, &head, -1, fl);
    draw_ears(e, &head, 18.f + g_spd * 0.18f + duck * 40.f + g_ear_wob * 25.f);
    if (g_shield) {
        e3d_mat b = mat_at(g_px, g_py + 12.f, g_pz, g_time * 90.f, 17.f);
        draw_obj(e, m_bubble, &b, 0x60E0FF, E3D_WIRE | E3D_DOUBLE_SIDED | E3D_UNLIT | E3D_NO_SHADOW);
    }
}

static void draw_world(e3d_t *e)
{
    const stage_t *st = &k_stage[stage_i()];
    /* the floor, moved in steps of two rows so its stripes stay put */
    float fx = floorf(g_px / (2.f * FLOOR_ROW)) * 2.f * FLOOR_ROW;
    e3d_mat m = m_trans(fx, 0, 0);
    draw_obj(e, m_floor[stage_i()], &m, -1, E3D_FLOOR | E3D_UNLIT);
    /* the trees beside the piste */
    /* Nothing is drawn that reaches back to the camera's plane (it is out of view there, and
     * triangles at the near plane can rasterise as stray lines). */
    float view = g_fast ? 800.f : 1000.f, near_x = g_cf[0] > 0.7f ? g_cam_p[0] + 14.f : -1e9f;
    for (float sx = floorf(fmaxf(near_x, g_px - 300.f) / STRIP_L) * STRIP_L; sx < g_px + view; sx += STRIP_L)
        for (int k = 0; k < NSEG; k++) {
            float x = sx + (float)k * (STRIP_L / NSEG);
            if (x < near_x || x > g_px + view)
                continue;
            m = m_trans(x, 0, 0);
            draw_obj(e, m_strip[k], &m, -1, E3D_FLAT | E3D_NO_SHADOW);
        }

    draw_rabbit(e);

    uint32_t shadow = g_fast ? E3D_NO_SHADOW : 0;
    for (int i = 0; i < MAX_OBJ; i++) {
        const obj_t *o = &g_obj[i];
        if (!o->on)
            continue;
        float dx = o->x - g_px;
        if (o->x < near_x + 12.f || dx > view)
            continue;
        switch (o->type) {
        case O_CARROT: {
            float bob = 1.2f * sinf(o->t * 4.f);
            m = mat_at(o->x, o->y + bob, o->z, o->t * 160.f, 1.f);
            m = mmul(m, m_rz(18.f));
            draw_obj(e, m_carrot, &m, g_gold_t > 0 ? 0xFFD040 : -1, E3D_FLAT | shadow);
            break;
        }
        case O_BALLOON: {
            float sway = 3.f * sinf(o->t * 1.7f);
            m = mat_at(o->x, o->y + 22.f + 1.5f * sinf(o->t * 2.1f), o->z + sway, 0, 1.f);
            draw_obj(e, m_balloon, &m, (int32_t)k_balloon[o->sub % NC(k_balloon)], E3D_NO_SHADOW);
            m = mat_at(o->x, o->y, o->z + sway * 0.6f, o->t * 60.f, 1.f);
            draw_obj(e, m_carrot, &m, g_gold_t > 0 ? 0xFFD040 : -1, E3D_FLAT | E3D_NO_SHADOW);
            break;
        }
        case O_ROCK:
            m = mat_at(o->x, 0, o->z, (float)i * 47.f, 1.f);
            draw_obj(e, m_rock, &m, -1, E3D_FLAT | shadow);
            break;
        case O_LOG:
        case O_HLOG:
            m = mat_at(o->x, 0, o->z, 0, 1.f);
            draw_obj(e, o->type == O_LOG ? m_log : m_hlog, &m, -1, shadow);
            break;
        case O_BANNER:
            m = mat_at(o->x, 0, 0, 0, 1.f);
            draw_obj(e, m_banner, &m, -1, E3D_FLAT | shadow);
            break;
        case O_TREE:
            m = mat_at(o->x, 0, o->z, (float)i * 33.f, 1.f);
            draw_obj(e, m_tree, &m, -1, E3D_FLAT | shadow);
            break;
        case O_SNOWMAN:
            m = mat_at(o->x, 0, o->z, 10.f * sinf(o->t * 2.f), 1.f);
            draw_obj(e, m_snowman, &m, -1, shadow);
            break;
        case O_RAMP:
            m = mat_at(o->x, 0, o->z, 0, 1.f);
            draw_obj(e, m_ramp, &m, -1, E3D_FLAT | E3D_NO_SHADOW);
            break;
        case O_BOOST: {
            m = mat_at(o->x, 0, o->z, 0, 1.f);
            uint32_t c = ((g_frame >> 2) & 1) ? 0xFFFFFF : 0x40E8FF;
            draw_obj(e, m_boost, &m, o->hit ? 0x80A0B0 : (int32_t)c, E3D_UNLIT | E3D_NO_SHADOW);
            break;
        }
        case O_FLAG: {
            /* the pennant points to the middle: flags on the right side are turned round */
            m = mat_at(o->x, 0, o->z, o->z > 0 ? 0.f : 180.f, 1.f);
            draw_obj(e, m_flag, &m, o->z > 0 ? 0xFF3030 : 0x2060FF, E3D_DOUBLE_SIDED | E3D_FLAT | shadow);
            break;
        }
        case O_PWR: {
            float bob = 2.f * sinf(o->t * 3.f);
            m = mat_at(o->x, o->y + bob, o->z, o->t * 140.f, 1.f);
            if (o->sub == P_MAGNET)
                draw_obj(e, m_magnet, &m, -1, shadow);
            else if (o->sub == P_SHIELD)
                draw_obj(e, m_gem, &m, 0x40D8FF, E3D_FLAT | shadow);
            else {
                m = mmul(m, m_scale(1.5f));
                draw_obj(e, m_carrot, &m, 0xFFD040, shadow);
            }
            /* a ring of sparkles */
            float a = o->t * 3.f;
            for (int k = 0; k < 3; k++) {
                float aa = a + (float)k * 2.094f;
                e3d_mat s = mat_at(o->x + cosf(aa) * 10.f, o->y + bob, o->z + sinf(aa) * 10.f, o->t * 200.f, 1.2f);
                draw_obj(e, m_part, &s, 0xFFFFA0, E3D_UNLIT | E3D_FLAT | E3D_NO_SHADOW);
            }
            break;
        }
        }
    }
    /* particles */
    int every = g_fast ? 2 : 1;
    for (int i = 0; i < MAX_PART; i += every) {
        const part_t *p = &g_part[i];
        if (p->life <= 0 || p->x < near_x)
            continue;
        float k = p->life / p->max;
        m = mat_at(p->x, p->y, p->z, (float)i * 40.f + g_time * 300.f, p->size * (0.4f + 0.6f * k));
        draw_obj(e, m_part, &m, (int32_t)p->rgb, E3D_UNLIT | E3D_FLAT | E3D_NO_SHADOW);
    }
    /* the avalanche: a giant snowball behind, when it is close */
    if (g_state == ST_RUN || g_state == ST_OVER) {
        float gap = g_gap;
        if (gap < 110.f && gap > -900.f) {
            float r = 34.f, th = g_time * 400.f;
            float bx = g_px - gap - 10.f, bz = g_state == ST_OVER ? g_pz : g_pz * 0.4f;
            e3d_mat b = mmul(mat_at(bx, r - 2.f, bz, 0, r), m_rz(-th));
            draw_obj(e, m_ball, &b, (int32_t)st->piste_a, E3D_NO_SHADOW);
            if (g_state == ST_OVER && gap < 0) {
                /* the rabbit, rolled up in it: the head and ears and skis stick out */
                e3d_mat on = mmul(mmul(m_trans(bx, r - 2.f, bz), m_rz(-th)), m_trans(0, r - 4.f, 0));
                e3d_mat head = mmul(on, m_rz(-20.f));
                draw_obj(e, m_head, &head, -1, E3D_NO_SHADOW);
                draw_ears(e, &head, 30.f + 25.f * sinf(g_time * 9.f));
                e3d_mat sk = mmul(mmul(mmul(m_trans(bx, r - 2.f, bz), m_rz(-th + 150.f)), m_trans(0, r - 3.f, 0)), m_rx(90.f));
                draw_obj(e, m_skis, &sk, -1, E3D_NO_SHADOW);
            }
        }
    }
}

static void apply_look(e3d_t *e)
{
    const stage_t *st = &k_stage[stage_i()];
    e3d_params *par = e3d_params_get(e);
    par->ambient = st->ambient + g_flash * 0.3f;
    par->diffuse = 0.75f;
    par->specular = 0.35f;
    par->shininess = 16.f;
    par->shadows = true;
    par->shadow_y = 0.5f;
    par->shadow_dark = 0.62f;
    par->fog_density = st->fog;
    par->fog_rgb565 = rgb565(st->haze);
    par->fog_keep_bg = true;
    par->dither = g_dither;
}

static void scene_begin(e3d_t *e, uint16_t *px)
{
    update_camera();
    e3d_camera *cam = e3d_cam(e);
    *cam = (e3d_camera){ .pos = { g_cam_p[0], g_cam_p[1], g_cam_p[2] }, .heading = g_cam_h, .pitch = g_cam_pitch };
    e3d_set_focal(e, FOCAL);
    const stage_t *st = &k_stage[stage_i()];
    *e3d_light_get(e) = (e3d_light){ .pos = { g_px - 260.f, 900.f, g_pz - 380.f }, .r = (float)(st->light >> 16),
                                     .g = (float)((st->light >> 8) & 255), .b = (float)(st->light & 255) };
    apply_look(e);
    background_frame();
    g_frame++;
    e3d_begin(e, px, W);
}

/* ── HUD ───────────────────────────────────────────────────────────────── */
static void text_at(uint16_t *px, int x, int y, const char *s, uint16_t col, int scale)
{
    e3d_text(px, W, W, H, x + scale, y + scale, s, 0x0000, scale);
    e3d_text(px, W, W, H, x, y, s, col, scale);
}
static int text_w(const char *s, int scale) { return (int)strlen(s) * 6 * scale - scale; }
static void text_c(uint16_t *px, int y, const char *s, uint16_t col, int scale)
{
    text_at(px, (W - text_w(s, scale)) / 2, y, s, col, scale);
}
static void text_r(uint16_t *px, int xr, int y, const char *s, uint16_t col, int scale)
{
    text_at(px, xr - text_w(s, scale), y, s, col, scale);
}
static void fill(uint16_t *px, int x, int y, int w, int h, uint16_t c)
{
    for (int j = y < 0 ? 0 : y; j < y + h && j < H; j++)
        for (int i = x < 0 ? 0 : x; i < x + w && i < W; i++)
            px[j * W + i] = c;
}
static void shade_box(uint16_t *px, int x, int y, int w, int h)
{
    for (int j = y < 0 ? 0 : y; j < y + h && j < H; j++)
        for (int i = x < 0 ? 0 : x; i < x + w && i < W; i++) {
            uint16_t c = px[j * W + i];
            px[j * W + i] = (uint16_t)((c >> 1) & 0x7BEF);
        }
}
static void frame_box(uint16_t *px, int x, int y, int w, int h, uint16_t c)
{
    fill(px, x, y, w, 1, c);
    fill(px, x, y + h - 1, w, 1, c);
    fill(px, x, y, 1, h, c);
    fill(px, x + w - 1, y, 1, h, c);
}
/* a small carrot icon, 7 x 10 */
static void carrot_icon(uint16_t *px, int x, int y)
{
    uint16_t o = rgb565(0xFF7A10), g = rgb565(0x40C040);
    fill(px, x + 2, y, 1, 3, g);
    fill(px, x + 4, y, 1, 3, g);
    fill(px, x + 3, y + 1, 1, 2, g);
    for (int r = 0; r < 7; r++) {
        int hw = 3 - r / 2;
        fill(px, x + 3 - hw, y + 3 + r, hw * 2 + 1, 1, o);
    }
}

static bool title_logo(uint16_t *px, int y, int scale)
{
    e3d_sprite s;
    if (!e3d_sprite_from_blob(&s, logo, sizeof logo) || s.w > W)
        return false;
    e3d_sprite_draw(px, W, W, H, (W - s.w) / 2, y - (s.h - 7 * scale) / 2, &s);
    return true;
}

/* falling snow, drawn over the frame */
#define MAX_FLAKE 260
static float s_flake[MAX_FLAKE][3];
static bool s_flake_init;
static void draw_snow(uint16_t *px, float dt)
{
    int n = k_stage[stage_i()].flakes;
    if (g_fast)
        n /= 2;
    if (n <= 0)
        return;
    if (!s_flake_init) {
        s_flake_init = true;
        for (int i = 0; i < MAX_FLAKE; i++) {
            s_flake[i][0] = frange(0, W);
            s_flake[i][1] = frange(0, H);
            s_flake[i][2] = frange(0.4f, 1.f);
        }
    }
    float wind = -g_vz * 0.6f + (stage_i() == 4 ? -90.f : -10.f);
    for (int i = 0; i < n && i < MAX_FLAKE; i++) {
        float *f = s_flake[i];
        float k = f[2];
        f[1] += (30.f + g_spd * 0.5f) * k * dt;
        f[0] += (wind + ((f[0] - W * 0.5f) * g_spd * 0.006f)) * k * dt;
        if (f[1] >= H || f[0] < 0 || f[0] >= W) {
            f[0] = frange(0, W);
            f[1] = frange(-10.f, 0.f);
        }
        int x = (int)f[0], y = (int)f[1];
        if (y < 0)
            continue;
        uint16_t c = k > 0.75f ? 0xFFFF : 0xDEFB;
        px[y * W + x] = c;
        if (k > 0.75f && x + 1 < W && y + 1 < H) {
            px[y * W + x + 1] = c;
            px[(y + 1) * W + x] = c;
            px[(y + 1) * W + x + 1] = c;
        }
    }
}

/* speed lines while boosting */
static void draw_speed_lines(uint16_t *px)
{
    if (g_boost_t <= 0 || g_state != ST_RUN)
        return;
    for (int k = 0; k < 14; k++) {
        float a = frange(0, 2.f * (float)M_PI);
        float r0 = frange(120.f, 170.f), r1 = r0 + frange(20.f, 50.f);
        for (float r = r0; r < r1; r += 1.f) {
            int x = (int)(W / 2 + cosf(a) * r * 1.3f), y = (int)(H / 2 + 10 + sinf(a) * r * 0.8f);
            if (x >= 0 && x < W && y >= 0 && y < H)
                px[y * W + x] = 0xFFFF;
        }
    }
}

static bool g_touch_ui;     /* show the touch boxes once touch has been used */

static void draw_hud(uint16_t *px, float fps, float dt)
{
    char buf[72];
    uint16_t white = 0xFFFF, yel = rgb565(0xFFE040), org = rgb565(0xFF9A30), dim = rgb565(0xC0C8D8),
             red = rgb565(0xFF4030), cyan = rgb565(0x60E0FF);
    bool blink = (g_frame >> 3) & 1;
    draw_snow(px, dt);
    draw_speed_lines(px);

    /* popups */
    for (int i = 0; i < MAX_POP; i++) {
        const pop_t *p = &g_pop[i];
        float sx, sy;
        if (p->t > 0 && project(p->x, p->y, p->z, &sx, &sy) && sx > 0 && sx < W && sy > 0 && sy < H - 10)
            text_at(px, (int)sx - text_w(p->s, 1) / 2, (int)sy, p->s, p->col, 1);
    }

    if (g_state == ST_TITLE) {
        shade_box(px, W / 2 - 150, 6, 300, 70);
        if (!title_logo(px, 14, 4))
            text_c(px, 14, "CARROT PEAK", org, 4);
        if (blink)
            text_c(px, 50, "PRESS A OR TAP TO PLAY", white, 1);
        snprintf(buf, sizeof buf, "BEST %d   %d M   CARROTS %d", g_best_score, g_best_dist, g_total_carrots);
        text_c(px, 64, buf, yel, 1);
        text_c(px, H - 22, "STEER  A JUMP  B DUCK  X Y TRICKS IN THE AIR", dim, 1);
        text_c(px, H - 11, "OUTRUN THE AVALANCHE", rgb565(0xA0D0FF), 1);
        text_r(px, W - 5, 4, "MENU", dim, 1);
        return;
    }

    /* score, multiplier */
    snprintf(buf, sizeof buf, "%d", g_score);
    text_at(px, 6, 4, buf, white, 2);
    int mx = 6;
    if (mult() > 1) {
        snprintf(buf, sizeof buf, "X%d", mult());
        text_at(px, mx, 22, buf, yel, 1);
        mx += text_w(buf, 1) + 6;
    }
    if (g_gold_t > 0) {
        snprintf(buf, sizeof buf, "GOLD X2 %d", (int)ceilf(g_gold_t));
        text_at(px, mx, 22, buf, rgb565(0xFFD040), 1);
        mx += text_w(buf, 1) + 6;
    }
    if (g_magnet_t > 0) {
        snprintf(buf, sizeof buf, "MAGNET %d", (int)ceilf(g_magnet_t));
        text_at(px, mx, 22, buf, rgb565(0xFF6060), 1);
        mx += text_w(buf, 1) + 6;
    }
    if (g_shield)
        text_at(px, mx, 22, "SHIELD", cyan, 1);
    if (g_gain_t > 0 && g_gain > 0 && g_state == ST_RUN) {
        snprintf(buf, sizeof buf, "+%d", g_gain);
        text_at(px, 6, 34, buf, g_gain_t > 1.0f ? white : yel, 1);
    }

    /* carrots and metres */
    snprintf(buf, sizeof buf, "%d", g_carrots);
    text_r(px, W - 6, 5, buf, org, 2);
    carrot_icon(px, W - 16 - text_w(buf, 2), 6);
    snprintf(buf, sizeof buf, "%d M", (int)dist_m());
    text_r(px, W - 6, 23, buf, dim, 1);

    /* the avalanche meter */
    if (g_state == ST_RUN || g_state == ST_OVER) {
        int bw = 110, bx = (W - bw) / 2, by = 6;
        float k = clampf(g_gap / 300.f, 0, 1);
        if (g_state == ST_OVER)
            k = 0;
        bool danger = g_gap < 70.f;
        fill(px, bx - 1, by - 1, bw + 2, 8, 0x0000);
        uint16_t c = danger ? (blink ? red : rgb565(0xFFB0A0)) : g_gap < 140.f ? yel : rgb565(0x80E080);
        fill(px, bx, by, (int)((float)bw * k), 6, c);
        fill(px, bx + (int)((float)bw * k), by, bw - (int)((float)bw * k), 6, rgb565(0x404860));
        text_c(px, by + 9, danger ? "AVALANCHE CLOSE" : "AVALANCHE", danger ? red : dim, 1);
    }

    if (g_state == ST_COUNT) {
        int n = 3 - (int)g_state_t;
        snprintf(buf, sizeof buf, "%d", n < 1 ? 1 : n);
        text_c(px, 70, buf, org, 6);
        text_c(px, 124, "GET READY", yel, 2);
        text_c(px, 146, "A JUMP   B DUCK   X Y TRICKS IN THE AIR", white, 1);
    } else if (g_state == ST_OVER) {
        shade_box(px, W / 2 - 130, 56, 260, 126);
        text_c(px, 64, "CAUGHT", white, 4);
        text_c(px, 96, "BY THE AVALANCHE", rgb565(0xA0D0FF), 1);
        snprintf(buf, sizeof buf, "SCORE %d", g_score);
        text_c(px, 112, buf, yel, 2);
        snprintf(buf, sizeof buf, "%d M   %d CARROTS   %d TRICKS", (int)dist_m(), g_carrots, g_tricks_run);
        text_c(px, 134, buf, white, 1);
        snprintf(buf, sizeof buf, "BEST COMBO %d   BEST %d", g_best_combo_run, g_best_score);
        text_c(px, 146, buf, dim, 1);
        if (g_new_best && blink)
            text_c(px, 158, "NEW BEST SCORE", org, 1);
        if (g_state_t > 1.5f)
            text_c(px, 170, "A OR TAP AGAIN   START MENU", white, 1);
    }

    if (g_msg_t > 0) {
        text_c(px, 52, g_msg, g_msg_col, 2);
        if (g_msg2[0])
            text_c(px, 70, g_msg2, white, 1);
    }
    if (g_hint_t > 0 && blink && g_state == ST_RUN)
        text_c(px, 150, g_hint, white, 1);

    /* touch boxes */
    if (g_touch_ui && (g_state == ST_RUN || g_state == ST_COUNT)) {
        frame_box(px, 4, H - 44, 70, 40, g_duck ? yel : dim);
        text_at(px, 4 + (70 - text_w("DUCK", 1)) / 2, H - 28, "DUCK", g_duck ? yel : dim, 1);
        frame_box(px, W - 74, H - 44, 70, 40, g_air ? yel : dim);
        text_at(px, W - 74 + (70 - text_w(g_air ? "TRICK" : "JUMP", 1)) / 2, H - 28, g_air ? "TRICK" : "JUMP",
                g_air ? yel : dim, 1);
    }
    if (g_state != ST_OVER) {
        frame_box(px, W - 30, 34, 24, 16, dim);
        text_at(px, W - 23, 39, "II", dim, 1);
    }
    if (g_show_fps) {
        snprintf(buf, sizeof buf, "%.0f FPS", (double)fps);
        text_at(px, 6, H - 11 - (g_touch_ui ? 46 : 0), buf, dim, 1);
    }
}

/* ── Input ─────────────────────────────────────────────────────────────── */
static uint32_t s_prev_btn = ~0u;
static int s_touch_n;
static bool s_jump_touch;

static float stick(int raw)
{
    const float dz = 0.15f;
    float v = clampf((float)raw / 30000.f, -1.f, 1.f), m = fabsf(v);
    if (m <= dz)
        return 0;
    float u = (m - dz) / (1.f - dz);
    return v < 0 ? -u : u;
}

static ctrl_t read_input(papp_surface_t *surf)
{
    ctrl_t c = { 0 };
    papp_gamepad_t pad = { 0 };
    uint32_t held = papp_input_gamepad(0, &pad) ? pad.buttons : 0;
    uint32_t press = held & ~s_prev_btn;
    s_prev_btn = held;
    if (held & PAPP_BTN_LEFT) c.steer -= 1.f;
    if (held & PAPP_BTN_RIGHT) c.steer += 1.f;
    if (c.steer == 0)
        c.steer = stick(pad.lx);
    if (press & (PAPP_BTN_A | PAPP_BTN_R1)) {
        c.jump = true;
        c.spin = true;
    }
    if (press & PAPP_BTN_X)
        c.spin = true;
    if (press & PAPP_BTN_Y)
        c.flip = true;
    if (held & (PAPP_BTN_B | PAPP_BTN_L1 | PAPP_BTN_DOWN) || pad.ly > 18000)
        c.duck = true;
    if (press & PAPP_BTN_B)
        c.flip = true;
    if (press & (PAPP_BTN_START | PAPP_BTN_SELECT))
        c.pause = true;
    if (press & PAPP_BTN_A)
        c.go = true;

    papp_touch_point_t tp[3];
    int n = papp_disp_touch(surf, tp, 3);
    bool first = n > 0 && s_touch_n == 0;
    bool jump_now = false;
    for (int i = 0; i < n; i++) {
        int x = tp[i].x, y = tp[i].y;
        if (g_state == ST_TITLE || g_state == ST_OVER) {
            if (first) {
                if (x > W - 50 && y < 30)
                    c.pause = true;
                else
                    c.tap = true;
            }
            continue;
        }
        g_touch_ui = true;
        if (x > W - 48 && y > 30 && y < 56) {
            if (first)
                c.pause = true;
        } else if (x < 78 && y > H - 48)
            c.duck = true;
        else if (x > W - 78 && y > H - 48)
            jump_now = true;
        else {
            /* steer towards the finger */
            float sx, sy;
            if (project(g_px, g_py + 10.f, g_pz, &sx, &sy))
                c.steer = clampf(((float)x - sx) / 45.f, -1.f, 1.f);
        }
    }
    if (jump_now && !s_jump_touch) {
        c.jump = true;
        c.spin = true;
    }
    s_jump_touch = jump_now;
    s_touch_n = n > 0 ? n : 0;
    return c;
}

/* ── Presenting: a thread hands one frame to the display while the next is drawn ── */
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

static e3d_t *g_e;

static void apply_quality(void)
{
    e3d_set_quality(g_e, g_fast ? E3D_QUALITY_FAST : E3D_QUALITY_STANDARD);
}

static void gm_click(int k)
{
    float f = k == 2 ? 880.f : k == 1 ? 660.f : 520.f;
    sfx(f, f, 35, WAVE_SQUARE, 0.07f);
}

static int menu_rows(const char *title, gm_row_t *rows, int n)
{
    papp_sem_take(g_pres_done, PAPP_WAIT_FOREVER);   /* nothing is being presented now */
    gm_ctx_t c = { g_surf, W, H, g_pres_buf, gm_click };
    int r = gm_menu(&c, title, rows, n, 0);
    papp_sem_give(g_pres_done);
    papp_input_flush();
    s_prev_btn = ~0u;          /* ignore the buttons still held */
    s_touch_n = 1;             /* and the touch that chose the row */
    return r;
}

/* the settings rows shared by both menus; applies and saves what changed */
static int s_q, s_di, s_snd;
static const char *const k_onoff[] = { "OFF", "ON" };
static const char *const k_modes[] = { "STANDARD", "HIGH FPS" };
static void settings_rows_begin(void)
{
    s_q = g_fast;
    s_di = g_dither;
    s_snd = g_sound_on;
}
static void settings_rows_end(void)
{
    if (s_q != (int)g_fast || s_di != (int)g_dither || s_snd != (int)g_sound_on) {
        g_fast = g_fast_set = s_q != 0;
        g_dither = g_dither_set = s_di != 0;
        g_sound_on = s_snd != 0;
        apply_quality();
        settings_io(true);
    }
}

static float g_start_m;

/* returns false to exit */
static bool title_menu(void)
{
    enum { A_PLAY, A_SET, A_EXIT };
    gm_row_t rows[6];
    int act[6], n = 0;
    settings_rows_begin();
    rows[n] = (gm_row_t)GM_ACT("PLAY");                        act[n++] = A_PLAY;
    rows[n] = (gm_row_t)GM_OPT("MODE", k_modes, 2, &s_q);      act[n++] = A_SET;
    rows[n] = (gm_row_t)GM_OPT("DITHER", k_onoff, 2, &s_di);   act[n++] = A_SET;
    rows[n] = (gm_row_t)GM_OPT("SOUND", k_onoff, 2, &s_snd);   act[n++] = A_SET;
    rows[n] = (gm_row_t)GM_ACT("EXIT");                        act[n++] = A_EXIT;
    int r = menu_rows("CARROT PEAK", rows, n);
    settings_rows_end();
    int a = r >= 0 && r < n ? act[r] : A_SET;
    if (a == A_PLAY)
        new_run(false, g_start_m);
    return a != A_EXIT && !papp_exit_requested();
}

static bool pause_menu(void)
{
    enum { A_RESUME, A_SET, A_RESTART, A_TITLE, A_EXIT };
    gm_row_t rows[8];
    int act[8], n = 0;
    settings_rows_begin();
    rows[n] = (gm_row_t)GM_ACT("RESUME");                      act[n++] = A_RESUME;
    rows[n] = (gm_row_t)GM_OPT("MODE", k_modes, 2, &s_q);      act[n++] = A_SET;
    rows[n] = (gm_row_t)GM_OPT("DITHER", k_onoff, 2, &s_di);   act[n++] = A_SET;
    rows[n] = (gm_row_t)GM_OPT("SOUND", k_onoff, 2, &s_snd);   act[n++] = A_SET;
    rows[n] = (gm_row_t)GM_ACT("RESTART");                     act[n++] = A_RESTART;
    rows[n] = (gm_row_t)GM_ACT("QUIT TO TITLE");               act[n++] = A_TITLE;
    rows[n] = (gm_row_t)GM_ACT("EXIT");                        act[n++] = A_EXIT;
    int r = menu_rows("PAUSED", rows, n);
    settings_rows_end();
    int a = r >= 0 && r < n ? act[r] : A_RESUME;
    if (a == A_RESTART)
        new_run(false, g_start_m);
    else if (a == A_TITLE)
        new_run(true, 0);
    return a != A_EXIT && !papp_exit_requested();
}

int main(int argc, char **argv)
{
    settings_io(false);
    bool play = false, nosound = false;
    int secs = 0;
    for (int i = 1; i < argc; i++) {
        if (!strcmp(argv[i], "auto"))
            g_auto = play = true;
        else if (!strcmp(argv[i], "fps"))
            g_show_fps = true;
        else if (!strcmp(argv[i], "hifps"))
            g_fast = true;
        else if (!strcmp(argv[i], "dither"))
            g_dither = true;
        else if (!strcmp(argv[i], "nosound"))
            nosound = true;
        else if (!strcmp(argv[i], "play"))
            play = true;
        else if (!strcmp(argv[i], "secs") && i + 1 < argc)
            secs = atoi(argv[++i]);
        else if (!strcmp(argv[i], "dist") && i + 1 < argc)
            g_start_m = clampf((float)atoi(argv[++i]), 0, 20000);
    }

    papp_surface_cfg_t cfg = { .width = W, .height = H, .format = PAPP_PIXFMT_RGB565,
                               .scale = PAPP_SCALE_FIT_ASPECT, .buffers = 1 };
    g_surf = papp_disp_surface_create(&cfg);
    uint16_t *fb[2];
    for (int i = 0; i < 2; i++)
        fb[i] = papp_alloc(sizeof(uint16_t) * W * H, PAPP_MEM_LARGE | PAPP_MEM_DMA, 64);
    g_pres_go = papp_sem_create(0, 1);
    g_pres_done = papp_sem_create(1, 1);
    papp_thread_cfg_t pcfg = { .name = "cp_present", .stack_size = 4096, .prio = PAPP_PRIO_HIGH, .core = 0 };
    papp_thread_t *pres = (g_surf && fb[0] && fb[1] && g_pres_go && g_pres_done)
                              ? papp_thread_create(presenter_main, NULL, &pcfg) : NULL;
    e3d_t *e = e3d_create(W, H, 2);
    bool ok = pres && e && b_init() && make_meshes();
    b_free();
    if (!ok) {
        papp_log("carrotpeak: out of memory\n");
        return 1;
    }
    e3d_set_background_rows(e, bg_row, NULL);
    g_e = e;
    apply_quality();
    records_io(false);

    g_snd_lock = papp_mutex_create(false);
    papp_audio_cfg_t acfg = { .rate = SR, .channels = 1, .format = PAPP_AUDIO_S16, .latency_ms = 60 };
    g_snd = g_snd_lock && !nosound ? papp_audio_open(&acfg) : NULL;
    papp_thread_cfg_t acfg_t = { .name = "cp_audio", .stack_size = 4096, .prio = PAPP_PRIO_HIGH, .core = 1 };
    papp_thread_t *aud = g_snd ? papp_thread_create(audio_main, NULL, &acfg_t) : NULL;
    if (!aud && g_snd) {
        papp_audio_close(g_snd);
        g_snd = NULL;
    }

    new_run(!play, play ? g_start_m : 0);
    papp_log("carrotpeak: running%s\n", g_auto ? " (auto)" : "");

    int cur = 0, frames = 0;
    int64_t last = papp_time_us(), stat_t = last, log_t = last, t0 = last;
    float fps = 0;
    bool run = true;
    while (run && !papp_exit_requested()) {
        int64_t now = papp_time_us();
        float dt = (float)(now - last) * 1e-6f;
        last = now;
        if (dt > 0.05f)
            dt = 0.05f;
        if (secs > 0 && now - t0 > (int64_t)secs * 1000000)
            break;
        ctrl_t in = read_input(g_surf);
        if (in.pause) {
            run = g_state == ST_TITLE ? title_menu() : pause_menu();
            last = papp_time_us();
            continue;
        }
        if (g_state == ST_TITLE && (in.go || in.tap)) {
            run = title_menu();
            last = papp_time_us();
            continue;
        }
        if (g_state == ST_OVER && g_state_t > 1.5f && (in.go || in.tap || (g_auto && g_state_t > 4.f))) {
            new_run(false, g_start_m);
            continue;
        }
        if (g_state == ST_TITLE || g_auto) {
            ctrl_t ai = { 0 };
            ai_control(&ai);
            update(&ai, dt);
        } else
            update(&in, dt);

        uint16_t *px = fb[cur];
        scene_begin(e, px);
        draw_world(e);
        e3d_end(e);
        draw_hud(px, fps, dt);

        frames++;
        if (now - stat_t >= 1000000) {
            fps = (float)frames * 1e6f / (float)(now - stat_t);
            frames = 0;
            stat_t = now;
        }
        if (now - log_t >= 5000000) {
            const e3d_stats *st = e3d_get_stats(e);
            int nobj = 0;
            for (int i = 0; i < MAX_OBJ; i++)
                nobj += g_obj[i].on;
            papp_log("carrotpeak: %.1f fps, state %d, %d m, spd %.0f, gap %.0f, score %d, carrots %d, things %d, "
                     "objs %d, tris %d/%d + %d shadow, geom %d us, raster %d us, sram %u\n",
                     (double)fps, g_state, (int)dist_m(), (double)g_spd, (double)g_gap, g_score, g_carrots, nobj,
                     st->objects, st->tris_drawn, st->tris_in, st->shadow_tris, st->t_geom_us, st->t_raster_us,
                     (unsigned)papp_mem_free_size(PAPP_MEM_FAST));
            log_t = now;
        }
        papp_sem_take(g_pres_done, PAPP_WAIT_FOREVER);
        g_pres_buf = px;
        papp_sem_give(g_pres_go);
        cur ^= 1;
    }

    papp_sem_take(g_pres_done, 1000);
    g_pres_buf = NULL;
    papp_sem_give(g_pres_go);
    papp_thread_join(pres, PAPP_WAIT_FOREVER, NULL);
    if (aud) {
        g_snd_quit = true;
        papp_thread_join(aud, 1000, NULL);
        papp_audio_close(g_snd);
    }
    if (g_snd_lock)
        papp_mutex_destroy(g_snd_lock);
    if (!g_demo && !g_auto && g_state != ST_OVER && g_score > g_best_score) {
        g_best_score = g_score;
        records_io(true);
    }
    e3d_destroy(e);
    free_meshes();
    papp_sem_destroy(g_pres_go);
    papp_sem_destroy(g_pres_done);
    papp_free(fb[0]);
    papp_free(fb[1]);
    papp_disp_surface_destroy(g_surf);
    return 0;
}
