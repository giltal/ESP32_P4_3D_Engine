/*
 * Whack-a-Mole 3D — a touch whack-a-mole game on the e3d engine.
 *
 * Twenty-five holes (5 x 5) in a wooden board on the lawn. Moles pop up and
 * duck back down; tap them before they hide. The round lasts 60 seconds and
 * gets faster as it goes, with more moles up at once near the end (up to 6).
 * Golden moles are worth five times as much, and hits in a row build a combo
 * multiplier (x2 at 5, x3 at 10, x4 at 15). A tap that misses, or a mole that
 * gets away, ends the combo. Several fingers at once work.
 *
 * Controls:
 *   touch                tap a mole to whack it; tap to start a round
 *   A / START            start a round (title and game-over screens)
 *   Y                    continue the saved round (title)
 *   the II button, START pause (during a round; the button is left of the X)
 *   B, or the X button   exit (the button is in the bottom-right corner)
 *
 * The pause menu: RESUME, MODE (STANDARD / HIGH FPS), SAVE GAME, SAVE AND EXIT, EXIT.
 * Tap a row (MODE: a tap switches it), or up/down and A, left/right for MODE, B / START
 * to resume. The title has CONTINUE (when a round is saved) and MODE buttons; a tap
 * anywhere else starts a new round. After a pause or Continue, "READY" for 2 s.
 *
 * The best score is kept in /sd/data/whackamole/best.txt, the settings (quality=0/1,
 * High FPS) in settings.txt, and a saved round (score, combo, time left, hits, taps,
 * escaped; the difficulty follows from the time left) in save.txt. The save stays
 * after Continue and is removed when a round ends.
 *
 * Arguments: `auto` = the computer plays (attract mode, for testing);
 *            `fps` = show the frame rate;
 *            `hifps` = start in High FPS mode (not saved);
 *            `savetest` = the computer plays and saves after 10 s, then exits;
 *            `continue` = load the saved round at start and go straight into it.
 */
#include "papp/papp.h"
#include "e3d.h"
#include "e3d_sprite.h"
#include "logo.h"   /* the title logo */

#include <math.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <sys/stat.h>

PAPP_MANIFEST(.id = "michael.whackamole", .name = "Whack-a-Mole 3D", .version = PAPP_APP_VERSION,
              .main_stack = 16384);

#define W 400
#define H 240

/* ── The board (world units; x = depth away from the camera, z = right, y = up) ── */
#define GRID       5
#define CELL       84.f         /* hole spacing */
#define CX         470.f        /* depth of the board's centre */
#define BOARD_Y    80.f         /* the board's top */
#define BORDER     24.f         /* board edge around the cells */
#define HOLE_R     25.f
#define RIM_W      6.f
#define RIM_H      4.f
#define PIPE_Y     4.f          /* bottom of each hole */
#define SEG        16           /* segments round a hole (a multiple of 8: the cell corners) */

#define MOLE_S      0.8f                        /* the mole model's scale */
#define MOLE_UP_Y   (BOARD_Y - 22.f * MOLE_S)   /* the mole's base when it is all the way up */
#define MOLE_DOWN_Y (PIPE_Y)                    /* ... and when it is hidden */
#define MOLE_TOP    (76.f * MOLE_S)             /* the top of its head above its base */

#define ROUND_S    60.f

/* Camera */
#define CAM_X     (CX - 400.f)
#define CAM_Y      600.f
#define FOCAL      330.f

#define TAP_R      34.f         /* how far (in frame pixels) a tap may land from a mole */

/* The exit button, bottom-right (frame pixels). Taps on it never whack. */
#define EXIT_W     22
#define EXIT_H     18
#define EXIT_X     (W - EXIT_W - 3)
#define EXIT_Y     (H - EXIT_H - 3)
#define EXIT_PAD   4            /* the touch area reaches a little past the drawn button */

static float hole_x(int r) { return CX + (float)(r - (GRID - 1) / 2) * CELL; }   /* row 0 is the near row */
static float hole_z(int c) { return (float)(c - (GRID - 1) / 2) * CELL; }

/* ── Sound: a few synthesised voices mixed on an audio thread (as in Shardwall) ── */
#define SR 22050
enum { WAVE_SQUARE, WAVE_TRI, WAVE_NOISE };

typedef struct {
    int   left, delay, total;
    float ph, f, fmul, vol;
    int   wave;
} voice_t;

#define NVOICES 8
static voice_t g_voice[NVOICES];
static papp_mutex_t *g_snd_lock;
static papp_audio_stream_t *g_snd;
static volatile bool g_snd_quit;
static uint32_t g_noise = 0x1234567u;

static void sfx_at(float f0, float f1, int ms, int wave, float vol, int delay_ms)
{
    if (!g_snd)
        return;
    papp_mutex_lock(g_snd_lock);
    int best = 0;
    for (int i = 0; i < NVOICES; i++) {
        if (g_voice[i].left == 0) {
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

static int audio_main(void *arg)
{
    static int16_t buf[256];
    while (!g_snd_quit && !papp_exit_requested()) {
        papp_mutex_lock(g_snd_lock);
        for (int i = 0; i < 256; i++) {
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
                if (v->wave == WAVE_SQUARE)
                    s = v->ph < 0.5f ? 1.f : -1.f;
                else if (v->wave == WAVE_TRI)
                    s = v->ph < 0.5f ? 4.f * v->ph - 1.f : 3.f - 4.f * v->ph;
                else {
                    g_noise = g_noise * 1664525u + 1013904223u;
                    s = (float)(int32_t)g_noise * (1.f / 2147483648.f);
                }
                acc += s * v->vol * env;
                v->ph += v->f * (1.f / SR);
                if (v->ph >= 1.f)
                    v->ph -= 1.f;
                v->f *= v->fmul;
                v->left--;
            }
            if (acc > 1.f) acc = 1.f;
            if (acc < -1.f) acc = -1.f;
            buf[i] = (int16_t)(acc * 26000.f);
        }
        papp_mutex_unlock(g_snd_lock);
        papp_audio_write(g_snd, buf, 256, 100);
    }
    return 0;
}

/* ── Mesh builder: parts added one by one, each triangle turned to face a given way ── */
typedef struct {
    float (*p)[3];
    e3d_tri *t;
    int nv, nt, cap_v, cap_t;
} mb_t;

static bool mb_init(mb_t *b, int cap_v, int cap_t)
{
    b->p = malloc(sizeof(float) * 3 * (size_t)cap_v);
    b->t = calloc((size_t)cap_t, sizeof(e3d_tri));
    b->nv = b->nt = 0;
    b->cap_v = cap_v;
    b->cap_t = cap_t;
    return b->p && b->t;
}

static int mb_v(mb_t *b, float x, float y, float z)
{
    if (b->nv >= b->cap_v)
        return 0;
    b->p[b->nv][0] = x;
    b->p[b->nv][1] = y;
    b->p[b->nv][2] = z;
    return b->nv++;
}

/* A triangle whose outward normal, (v0 - v1) x (v2 - v1), points along dir. */
static void mb_tri(mb_t *b, int a, int c1, int c2, uint32_t rgb, const float dir[3])
{
    if (b->nt >= b->cap_t)
        return;
    float *p0 = b->p[a], *p1 = b->p[c1], *p2 = b->p[c2];
    float u[3] = { p0[0] - p1[0], p0[1] - p1[1], p0[2] - p1[2] };
    float v[3] = { p2[0] - p1[0], p2[1] - p1[1], p2[2] - p1[2] };
    float n[3] = { u[1] * v[2] - u[2] * v[1], u[2] * v[0] - u[0] * v[2], u[0] * v[1] - u[1] * v[0] };
    e3d_tri *t = &b->t[b->nt++];
    t->v[0] = (uint16_t)a;
    if (n[0] * dir[0] + n[1] * dir[1] + n[2] * dir[2] >= 0) {
        t->v[1] = (uint16_t)c1;
        t->v[2] = (uint16_t)c2;
    } else {
        t->v[1] = (uint16_t)c2;
        t->v[2] = (uint16_t)c1;
    }
    t->r = (uint8_t)(rgb >> 16);
    t->g = (uint8_t)(rgb >> 8);
    t->b = (uint8_t)rgb;
}

/* Facing away from (in = false) or towards (in = true) the point ctr. */
static void mb_tri_from(mb_t *b, int a, int c1, int c2, uint32_t rgb, const float ctr[3], bool in)
{
    float d[3];
    for (int k = 0; k < 3; k++) {
        d[k] = (b->p[a][k] + b->p[c1][k] + b->p[c2][k]) / 3.f - ctr[k];
        if (in)
            d[k] = -d[k];
    }
    mb_tri(b, a, c1, c2, rgb, d);
}

static void mb_quad(mb_t *b, int a, int c1, int c2, int c3, uint32_t rgb, const float dir[3])
{
    mb_tri(b, a, c1, c2, rgb, dir);
    mb_tri(b, a, c2, c3, rgb, dir);
}

static void mb_ellipsoid(mb_t *b, float cx, float cy, float cz, float rx, float ry, float rz,
                         int slices, int stacks, uint32_t rgb)
{
    const float ctr[3] = { cx, cy, cz };
    int top = mb_v(b, cx, cy + ry, cz);
    int ring0 = b->nv;
    for (int i = 1; i < stacks; i++) {
        float ph = (float)M_PI * (float)i / (float)stacks;
        for (int j = 0; j < slices; j++) {
            float th = 2.f * (float)M_PI * (float)j / (float)slices;
            mb_v(b, cx + rx * sinf(ph) * cosf(th), cy + ry * cosf(ph), cz + rz * sinf(ph) * sinf(th));
        }
    }
    int bot = mb_v(b, cx, cy - ry, cz);
    for (int j = 0; j < slices; j++) {
        int j1 = (j + 1) % slices;
        mb_tri_from(b, top, ring0 + j, ring0 + j1, rgb, ctr, false);
        int last = ring0 + (stacks - 2) * slices;
        mb_tri_from(b, bot, last + j, last + j1, rgb, ctr, false);
        for (int i = 0; i < stacks - 2; i++) {
            int a = ring0 + i * slices;
            int n = a + slices;
            mb_tri_from(b, a + j, a + j1, n + j1, rgb, ctr, false);
            mb_tri_from(b, a + j, n + j1, n + j, rgb, ctr, false);
        }
    }
}

/* A tube round the y axis at (cx, cz) from y0 to y1; faces outwards, or inwards when in.
 * Its first corner is at angle ph. */
static void mb_tube(mb_t *b, float cx, float cz, float y0, float y1, float r, int seg, uint32_t rgb, bool in,
                    float ph)
{
    int base = b->nv;
    for (int j = 0; j < seg; j++) {
        float th = 2.f * (float)M_PI * (float)j / (float)seg + ph;
        mb_v(b, cx + r * cosf(th), y0, cz + r * sinf(th));
        mb_v(b, cx + r * cosf(th), y1, cz + r * sinf(th));
    }
    for (int j = 0; j < seg; j++) {
        int j1 = (j + 1) % seg;
        float th = 2.f * (float)M_PI * ((float)j + 0.5f) / (float)seg + ph;
        float d[3] = { cosf(th), 0, sinf(th) };
        if (in) {
            d[0] = -d[0];
            d[2] = -d[2];
        }
        mb_quad(b, base + 2 * j, base + 2 * j + 1, base + 2 * j1 + 1, base + 2 * j1, rgb, d);
    }
}

/* A flat ring (or disc, r0 = 0) at height y, facing up or down. */
static void mb_ring(mb_t *b, float cx, float cz, float y, float r0, float r1, int seg, uint32_t rgb, bool up)
{
    const float d[3] = { 0, up ? 1.f : -1.f, 0 };
    int base = b->nv;
    if (r0 <= 0) {
        int c = mb_v(b, cx, y, cz);
        for (int j = 0; j < seg; j++) {
            float th = 2.f * (float)M_PI * (float)j / (float)seg;
            mb_v(b, cx + r1 * cosf(th), y, cz + r1 * sinf(th));
        }
        for (int j = 0; j < seg; j++)
            mb_tri(b, c, c + 1 + j, c + 1 + (j + 1) % seg, rgb, d);
        return;
    }
    for (int j = 0; j < seg; j++) {
        float th = 2.f * (float)M_PI * (float)j / (float)seg;
        mb_v(b, cx + r0 * cosf(th), y, cz + r0 * sinf(th));
        mb_v(b, cx + r1 * cosf(th), y, cz + r1 * sinf(th));
    }
    for (int j = 0; j < seg; j++) {
        int j1 = (j + 1) % seg;
        mb_quad(b, base + 2 * j, base + 2 * j + 1, base + 2 * j1 + 1, base + 2 * j1, rgb, d);
    }
}

static e3d_mesh *mb_finish(mb_t *b, float crease)
{
    e3d_mesh *m = e3d_mesh_create(b->nv, b->nt);
    if (m) {
        memcpy(m->pos, b->p, sizeof(float) * 3 * (size_t)b->nv);
        for (int i = 0; i < b->nt; i++) {
            m->tris[i].v[0] = b->t[i].v[0];
            m->tris[i].v[1] = b->t[i].v[1];
            m->tris[i].v[2] = b->t[i].v[2];
            m->tris[i].r = b->t[i].r;
            m->tris[i].g = b->t[i].g;
            m->tris[i].b = b->t[i].b;
        }
        e3d_mesh_finish(m, crease);
    }
    free(b->p);
    free(b->t);
    return m;
}


/* ── The meshes ──────────────────────────────────────────────────────────── */
#define C_TOP    0x78B848u   /* board top: turf */
#define C_SIDE   0x9A6234u   /* board sides: wood */
#define C_PIPE   0x3A2616u
#define C_PIT    0x120C08u
#define C_RIM    0x8C6038u

static e3d_mesh *m_ground, *m_board[GRID], *m_frame, *m_mole, *m_gold, *m_spark;

/* The board: a turf top with a round hole in each cell, a raised lip round each hole,
 * a dark pipe under it, and the border round the cells. Its wooden sides down to the
 * lawn are a mesh of their own (make_frame), the only part that casts a shadow: the
 * board's shadow is the box's, and the holes' thousands of triangles would only cast
 * it again underneath the board.
 * One mesh per row of holes (the last one has the border too): the engine shares out
 * its geometry work between the two cores an object at a time, and one board of over
 * 3000 triangles kept one core busy while the other waited. */
static e3d_mesh *make_board(int row)
{
    mb_t b;
    if (!mb_init(&b, 2000, 2000))
        return NULL;
    const float up[3] = { 0, 1, 0 };
    float half = CELL * 0.5f;
    for (int r = row, c = 0; c < GRID; c++) {
        float hx = hole_x(r), hz = hole_z(c);
        int base = b.nv;
        for (int j = 0; j < SEG; j++) {
            float th = 2.f * (float)M_PI * (float)j / (float)SEG;
            float cs = cosf(th), sn = sinf(th);
            float t = half / fmaxf(fabsf(cs), fabsf(sn));   /* out to the cell's square edge */
            mb_v(&b, hx + (HOLE_R + RIM_W) * cs, BOARD_Y, hz + (HOLE_R + RIM_W) * sn);
            mb_v(&b, hx + t * cs, BOARD_Y, hz + t * sn);
        }
        for (int j = 0; j < SEG; j++) {
            int j1 = (j + 1) % SEG;
            mb_quad(&b, base + 2 * j, base + 2 * j + 1, base + 2 * j1 + 1, base + 2 * j1, C_TOP, up);
        }
        mb_tube(&b, hx, hz, BOARD_Y, BOARD_Y + RIM_H, HOLE_R + RIM_W, SEG, C_RIM, false, 0);
        mb_ring(&b, hx, hz, BOARD_Y + RIM_H, HOLE_R, HOLE_R + RIM_W, SEG, C_RIM, true);
        /* the pipe: eight sides, just round the rim's opening and just under its top, so
         * that its corners stay hidden under the rim and the turf; dark, so the sides
         * don't show */
        mb_tube(&b, hx, hz, PIPE_Y, BOARD_Y + RIM_H - 0.5f, HOLE_R / cosf((float)M_PI / 8.f) + 0.5f, 8,
                C_PIPE, true, (float)M_PI / 8.f);
        /* the pit: a square under the pipe (the turf hides what reaches past it) */
        const float pr = HOLE_R * 1.15f;
        int p0 = mb_v(&b, hx - pr, PIPE_Y, hz - pr), p1 = mb_v(&b, hx + pr, PIPE_Y, hz - pr);
        int p2 = mb_v(&b, hx + pr, PIPE_Y, hz + pr), p3 = mb_v(&b, hx - pr, PIPE_Y, hz + pr);
        mb_quad(&b, p0, p1, p2, p3, C_PIT, up);
    }
    if (row != GRID - 1)
        return mb_finish(&b, 35.f);
    /* the border round the cells */
    float ix0 = hole_x(0) - half, ix1 = hole_x(GRID - 1) + half;
    float iz0 = hole_z(0) - half, iz1 = hole_z(GRID - 1) + half;
    float ox0 = ix0 - BORDER, ox1 = ix1 + BORDER, oz0 = iz0 - BORDER, oz1 = iz1 + BORDER;
    int o[4] = { mb_v(&b, ox0, BOARD_Y, oz0), mb_v(&b, ox1, BOARD_Y, oz0), mb_v(&b, ox1, BOARD_Y, oz1),
                 mb_v(&b, ox0, BOARD_Y, oz1) };
    int in[4] = { mb_v(&b, ix0, BOARD_Y, iz0), mb_v(&b, ix1, BOARD_Y, iz0), mb_v(&b, ix1, BOARD_Y, iz1),
                  mb_v(&b, ix0, BOARD_Y, iz1) };
    for (int k = 0; k < 4; k++)
        mb_quad(&b, o[k], o[(k + 1) % 4], in[(k + 1) % 4], in[k], C_SIDE, up);
    return mb_finish(&b, 35.f);
}

/* The board's wooden sides, from its top down to the lawn. They stop just above the
 * shadow plane (shadow_y = 1): a corner below it would keep a triangle from casting.
 * Drawn double-sided, so the far sides cast too and the four make the box's shadow. */
#define FRAME_Y0 1.5f
static e3d_mesh *make_frame(void)
{
    mb_t b;
    if (!mb_init(&b, 8, 8))
        return NULL;
    float half = CELL * 0.5f;
    float ox0 = hole_x(0) - half - BORDER, ox1 = hole_x(GRID - 1) + half + BORDER;
    float oz0 = hole_z(0) - half - BORDER, oz1 = hole_z(GRID - 1) + half + BORDER;
    int o[4] = { mb_v(&b, ox0, BOARD_Y, oz0), mb_v(&b, ox1, BOARD_Y, oz0), mb_v(&b, ox1, BOARD_Y, oz1),
                 mb_v(&b, ox0, BOARD_Y, oz1) };
    int g[4] = { mb_v(&b, ox0, FRAME_Y0, oz0), mb_v(&b, ox1, FRAME_Y0, oz0), mb_v(&b, ox1, FRAME_Y0, oz1),
                 mb_v(&b, ox0, FRAME_Y0, oz1) };
    const float out[4][3] = { { 0, 0, -1 }, { 1, 0, 0 }, { 0, 0, 1 }, { -1, 0, 0 } };
    for (int k = 0; k < 4; k++)
        mb_quad(&b, o[k], o[(k + 1) % 4], g[(k + 1) % 4], g[k], C_SIDE, out[k]);
    return mb_finish(&b, 35.f);
}

/* The mole, base at y = 0, looking towards -x (the camera), scaled by s. */
static e3d_mesh *make_mole(uint32_t fur, uint32_t paw, float s)
{
    mb_t b;
    if (!mb_init(&b, 700, 1400))
        return NULL;
    /* a few pixels across on screen: the small parts need few sides */
    mb_ellipsoid(&b, 0, 36 * s, 0, 25 * s, 38 * s, 25 * s, 10, 6, fur);                    /* body */
    mb_ellipsoid(&b, -21 * s, 42 * s, 0, 12 * s, 9 * s, 13 * s, 6, 4, 0xE8B890u);           /* snout */
    mb_ellipsoid(&b, -33 * s, 45 * s, 0, 5 * s, 5 * s, 5 * s, 5, 3, 0xF06080u);             /* nose */
    mb_ellipsoid(&b, -27 * s, 32 * s, 0, 3 * s, 5 * s, 6 * s, 4, 3, 0xFFFFF0u);             /* teeth */
    for (int k = -1; k <= 1; k += 2) {
        mb_ellipsoid(&b, -18 * s, 57 * s, 10 * s * k, 4.5f * s, 5 * s, 4.5f * s, 5, 3, 0x101010u);   /* eyes */
        mb_ellipsoid(&b, -2 * s, 70 * s, 17 * s * k, 4 * s, 7 * s, 7 * s, 5, 3, paw);                /* ears */
        mb_ellipsoid(&b, -27 * s, 25 * s, 19 * s * k, 9 * s, 5 * s, 8 * s, 5, 3, paw);               /* paws */
    }
    return mb_finish(&b, 60.f);
}

/* A little star burst piece: an octahedron. */
static e3d_mesh *make_spark(void)
{
    mb_t b;
    if (!mb_init(&b, 6, 8))
        return NULL;
    const float c[3] = { 0, 0, 0 };
    int v[6] = { mb_v(&b, 4, 0, 0), mb_v(&b, -4, 0, 0), mb_v(&b, 0, 4, 0),
                 mb_v(&b, 0, -4, 0), mb_v(&b, 0, 0, 4), mb_v(&b, 0, 0, -4) };
    for (int i = 0; i < 2; i++)
        for (int j = 2; j < 4; j++)
            for (int k = 4; k < 6; k++)
                mb_tri_from(&b, v[i], v[j], v[k], 0xFFFFFFu, c, false);
    return mb_finish(&b, 10.f);
}

/* ── Game state ──────────────────────────────────────────────────────────── */
enum { M_DOWN, M_RISE, M_UP, M_FALL, M_HIT };

typedef struct {
    int   state;
    float h;          /* 0 = hidden .. 1 = all the way up */
    float t;          /* time left in M_UP, or the squash time in M_HIT */
    float up_time;
    bool  gold;
} mole_t;

typedef struct {
    float p[3], v[3], rot, life;
    int32_t color;
    bool  alive;
} spark_t;

typedef struct {
    float p[3], life;
    char  text[16];
    uint16_t color;
} popup_t;

typedef struct {       /* a ring on the screen where a tap landed */
    float x, y, life;
    bool  hit;
} tapfx_t;

enum { G_TITLE, G_PLAY, G_OVER, G_PAUSE };

#define MAX_SPARKS 48
#define MAX_POPUPS 10
#define MAX_TAPS   8

static mole_t  g_mole[GRID][GRID];
static spark_t g_spark[MAX_SPARKS];
static popup_t g_popup[MAX_POPUPS];
static tapfx_t g_tapfx[MAX_TAPS];
static int     g_game = G_TITLE;
static float   g_time_left, g_spawn_t, g_t, g_shake, g_over_t;
static int     g_score, g_best, g_combo, g_hits, g_taps, g_escaped;
static bool    g_new_best, g_auto, g_show_fps;
static float   g_fps;
static bool    g_fast;          /* High FPS mode */
#define COUNT_S 2.f
static float   g_count;         /* "READY" before play goes on (after a pause or Continue) */
static int     s_last_tick = -1;
static char    g_note[24];      /* a short message ("GAME SAVED") ... */
static float   g_note_t;        /* ... and how long it stays */

static float frand(void) { return (float)rand() / (float)RAND_MAX; }

static void note(const char *s)
{
    snprintf(g_note, sizeof(g_note), "%s", s);
    g_note_t = 1.5f;
}

/* ── Best score, settings and the saved round ────────────────────────────── */
#define DATA_DIR      "/sd/data/whackamole"
#define BEST_PATH     DATA_DIR "/best.txt"
#define SETTINGS_PATH DATA_DIR "/settings.txt"
#define SAVE_PATH     DATA_DIR "/save.txt"

static void data_dir(void)
{
    mkdir("/sd/data", 0777);
    mkdir(DATA_DIR, 0777);
}

/* key=value lines; a file from before a key was added just lacks it */
static void settings_load(void)
{
    FILE *f = fopen(SETTINGS_PATH, "r");
    if (!f)
        return;
    char line[64];
    int v;
    while (fgets(line, sizeof(line), f))
        if (sscanf(line, "quality=%d", &v) == 1)
            g_fast = v != 0;
    fclose(f);
}

static void settings_save(void)
{
    data_dir();
    FILE *f = fopen(SETTINGS_PATH, "w");
    if (f) {
        fprintf(f, "quality=%d\n", g_fast ? 1 : 0);
        fclose(f);
    } else
        papp_log("whackamole: could not save the settings\n");
}

static void apply_quality(e3d_t *e)
{
    e3d_set_quality(e, g_fast ? E3D_QUALITY_FAST : E3D_QUALITY_STANDARD);
}

static void best_load(void)
{
    FILE *f = fopen(BEST_PATH, "r");
    if (f) {
        if (fscanf(f, "%d", &g_best) != 1)
            g_best = 0;
        fclose(f);
    }
}

static void best_save(void)
{
    data_dir();
    FILE *f = fopen(BEST_PATH, "w");
    if (f) {
        fprintf(f, "%d\n", g_best);
        fclose(f);
    } else
        papp_log("whackamole: could not save the best score\n");
}

/* ── Projection (for touch and the score pop-ups) ────────────────────────── */
static bool project(const e3d_camera *cam, const float p[3], float *sx, float *sy)
{
    float h = cam->heading * (float)M_PI / 180.f, pt = cam->pitch * (float)M_PI / 180.f;
    float f[3] = { cosf(pt) * cosf(h), sinf(pt), cosf(pt) * sinf(h) };
    float r[3] = { -sinf(h), 0, cosf(h) };
    float u[3] = { r[1] * f[2] - r[2] * f[1], r[2] * f[0] - r[0] * f[2], r[0] * f[1] - r[1] * f[0] };
    float d[3] = { p[0] - cam->pos[0], p[1] - cam->pos[1], p[2] - cam->pos[2] };
    float z = d[0] * f[0] + d[1] * f[1] + d[2] * f[2];
    if (z < 1.f)
        return false;
    *sx = W * 0.5f + FOCAL * (d[0] * r[0] + d[1] * r[1] + d[2] * r[2]) / z;
    *sy = H * 0.5f - FOCAL * (d[0] * u[0] + d[1] * u[1] + d[2] * u[2]) / z;
    return true;
}

/* ── Game logic ──────────────────────────────────────────────────────────── */
static void reset_round(void)
{
    memset(g_mole, 0, sizeof(g_mole));
    memset(g_spark, 0, sizeof(g_spark));
    memset(g_popup, 0, sizeof(g_popup));
    g_time_left = ROUND_S;
    g_spawn_t = 0.8f;
    g_score = g_combo = g_hits = g_taps = g_escaped = 0;
    g_new_best = false;
    g_count = 0;
    s_last_tick = -1;
}

/* The saved round: "WHACKAMOLE 1" (the format), then key=value lines. The moles on the
 * board are not kept: it goes on with an empty board after "READY". */
static bool g_has_save;
static int  g_save_score, g_save_secs;

/* v: score, combo, time left (ms), hits, taps, escaped */
static bool save_read(int v[6])
{
    FILE *f = fopen(SAVE_PATH, "r");
    if (!f)
        return false;
    bool ok = fscanf(f, "WHACKAMOLE 1 score=%d combo=%d time=%d hits=%d taps=%d escaped=%d", &v[0], &v[1], &v[2],
                     &v[3], &v[4], &v[5]) == 6 &&
              v[0] >= 0 && v[1] >= 0 && v[2] > 0 && v[2] <= (int)(ROUND_S * 1000.f) && v[3] >= 0 && v[4] >= v[3] &&
              v[5] >= 0;
    fclose(f);
    return ok;
}

static void save_peek(void)
{
    int v[6];
    g_has_save = save_read(v);
    if (g_has_save) {
        g_save_score = v[0];
        g_save_secs = (v[2] + 999) / 1000;
    }
}

static bool save_round(void)
{
    if (g_game != G_PLAY && g_game != G_PAUSE)
        return false;
    data_dir();
    FILE *f = fopen(SAVE_PATH, "w");
    if (!f) {
        papp_log("whackamole: cannot write %s\n", SAVE_PATH);
        return false;
    }
    int ms = (int)(g_time_left * 1000.f);
    if (ms < 1)
        ms = 1;
    fprintf(f, "WHACKAMOLE 1\nscore=%d\ncombo=%d\ntime=%d\nhits=%d\ntaps=%d\nescaped=%d\n", g_score, g_combo, ms, g_hits,
            g_taps, g_escaped);
    bool ok = fclose(f) == 0;
    if (ok) {
        g_has_save = true;
        g_save_score = g_score;
        g_save_secs = (ms + 999) / 1000;
    }
    papp_log("whackamole: %s, score %d, %.1f s left\n", ok ? "saved" : "could not save", g_score,
             (double)g_time_left);
    return ok;
}

/* the saved round, back in play after "READY"; the save stays until a round ends */
static bool load_round(void)
{
    int v[6];
    if (!save_read(v)) {
        papp_log("whackamole: no saved round, or it is damaged\n");
        g_has_save = false;
        return false;
    }
    reset_round();
    g_score = v[0];
    g_combo = v[1];
    g_time_left = (float)v[2] / 1000.f;
    g_hits = v[3];
    g_taps = v[4];
    g_escaped = v[5];
    g_game = G_PLAY;
    g_count = COUNT_S;
    papp_log("whackamole: continued, score %d, %.1f s left\n", g_score, (double)g_time_left);
    return true;
}

static void add_popup(float x, float y, float z, const char *text, uint16_t color)
{
    int best = 0;
    for (int i = 0; i < MAX_POPUPS; i++)
        if (g_popup[i].life < g_popup[best].life)
            best = i;
    popup_t *p = &g_popup[best];
    p->p[0] = x;
    p->p[1] = y;
    p->p[2] = z;
    p->life = 0.9f;
    p->color = color;
    snprintf(p->text, sizeof(p->text), "%s", text);
}

static void add_tapfx(float x, float y, bool hit)
{
    int best = 0;
    for (int i = 0; i < MAX_TAPS; i++)
        if (g_tapfx[i].life < g_tapfx[best].life)
            best = i;
    g_tapfx[best] = (tapfx_t){ .x = x, .y = y, .life = 0.25f, .hit = hit };
}

static void burst(float x, float y, float z, int n, int32_t color, float speed)
{
    if (g_fast)
        n = (n + 1) / 2;   /* High FPS: half the pieces */
    for (int i = 0; i < MAX_SPARKS && n > 0; i++) {
        spark_t *s = &g_spark[i];
        if (s->alive)
            continue;
        float a = frand() * 2.f * (float)M_PI, sp = (70.f + frand() * 100.f) * speed;
        *s = (spark_t){ .p = { x, y, z }, .v = { cosf(a) * sp, (140.f + frand() * 140.f) * speed, sinf(a) * sp },
                        .rot = frand() * 360.f, .life = 0.45f + frand() * 0.3f, .color = color, .alive = true };
        n--;
    }
}

static int moles_up(void)
{
    int n = 0;
    for (int r = 0; r < GRID; r++)
        for (int c = 0; c < GRID; c++)
            n += g_mole[r][c].state != M_DOWN;
    return n;
}

static void spawn_mole(float diff, bool quiet)
{
    int free_r[GRID * GRID], free_c[GRID * GRID], n = 0;
    for (int r = 0; r < GRID; r++)
        for (int c = 0; c < GRID; c++)
            if (g_mole[r][c].state == M_DOWN) {
                free_r[n] = r;
                free_c[n] = c;
                n++;
            }
    if (!n)
        return;
    int k = rand() % n;
    mole_t *m = &g_mole[free_r[k]][free_c[k]];
    m->state = M_RISE;
    m->h = 0;
    m->gold = frand() < 0.08f;
    m->up_time = (1.15f - 0.55f * diff) * (0.8f + 0.4f * frand());
    if (m->gold)
        m->up_time *= 0.75f;
    if (!quiet)
        sfx(m->gold ? 700.f : 420.f, m->gold ? 1400.f : 820.f, 70, WAVE_TRI, 0.16f);
}

/* the mole's base height */
static float mole_y(const mole_t *m)
{
    float h = m->h;
    h = h * h * (3.f - 2.f * h);   /* smooth in and out */
    return MOLE_DOWN_Y + (MOLE_UP_Y - MOLE_DOWN_Y) * h;
}

static void update_moles(float dt, bool playing, bool spawn)
{
    float diff = playing ? 1.f - g_time_left / ROUND_S : 0.3f;
    /* new moles: the gap between them shrinks and more may be up at once */
    g_spawn_t -= dt;
    int max_up = 2 + (int)(diff * 4.5f);
    if (spawn && g_spawn_t <= 0) {
        if (moles_up() < max_up)
            spawn_mole(diff, !playing);
        g_spawn_t = (0.8f - 0.5f * diff) * (0.6f + 0.6f * frand());
    }
    for (int r = 0; r < GRID; r++)
        for (int c = 0; c < GRID; c++) {
            mole_t *m = &g_mole[r][c];
            switch (m->state) {
            case M_RISE:
                m->h += dt / 0.16f;
                if (m->h >= 1.f) {
                    m->h = 1.f;
                    m->state = M_UP;
                    m->t = m->up_time;
                }
                break;
            case M_UP:
                m->t -= dt;
                if (m->t <= 0)
                    m->state = M_FALL;
                break;
            case M_FALL:
                m->h -= dt / 0.2f;
                if (m->h <= 0) {
                    m->h = 0;
                    m->state = M_DOWN;
                    if (playing) {   /* got away */
                        g_escaped++;
                        g_combo = 0;
                    }
                }
                break;
            case M_HIT:
                m->t += dt;
                if (m->t > 0.28f) {
                    m->h -= dt / 0.12f;
                    if (m->h <= 0) {
                        m->h = 0;
                        m->state = M_DOWN;
                    }
                }
                break;
            }
        }
}

static bool hittable(const mole_t *m)
{
    return (m->state == M_RISE || m->state == M_UP || m->state == M_FALL) && m->h > 0.3f;
}

/* Which hole a tap at (sx, sy) is for: the mole closest to the finger (its head or body,
 * whichever is nearer), or else the closest hole. Returns false if it is not near any. */
static bool pick(const e3d_camera *cam, float sx, float sy, int *pr, int *pc, bool *on_mole)
{
    float best = 1e9f;
    *pr = *pc = -1;
    *on_mole = false;
    for (int r = 0; r < GRID; r++)
        for (int c = 0; c < GRID; c++) {
            mole_t *m = &g_mole[r][c];
            bool up = hittable(m);
            float y0 = up ? mole_y(m) : BOARD_Y;
            /* along the mole's height (or just the hole's mouth): the nearest of a few points */
            float d2 = 1e9f;
            int n = up ? 3 : 1;
            for (int k = 0; k < n; k++) {
                float p[3] = { hole_x(r), up ? y0 + MOLE_TOP * (0.35f + 0.3f * (float)k) : y0, hole_z(c) }, x, y;
                if (!project(cam, p, &x, &y))
                    continue;
                float dx = x - sx, dy = y - sy;
                d2 = fminf(d2, dx * dx + dy * dy);
            }
            float lim = up ? TAP_R : TAP_R * 0.7f;
            if (d2 > lim * lim)
                continue;
            if (up)
                d2 *= 0.5f;   /* a mole wins over an empty hole beside it */
            if (d2 < best) {
                best = d2;
                *pr = r;
                *pc = c;
                *on_mole = up;
            }
        }
    return *pr >= 0;
}

/* A tap: hit the mole under it, or miss. */
static void whack(const e3d_camera *cam, float sx, float sy, bool playing)
{
    int r, c;
    bool on_mole;
    if (playing)
        g_taps++;
    if (!pick(cam, sx, sy, &r, &c, &on_mole) || !on_mole) {
        add_tapfx(sx, sy, false);
        sfx(150.f, 60.f, 80, WAVE_NOISE, 0.22f);
        if (r >= 0)
            burst(hole_x(r), BOARD_Y + RIM_H, hole_z(c), 4, 0x8C6038, 0.6f);   /* a puff of dirt */
        if (playing && g_combo > 0 && r >= 0)
            add_popup(hole_x(r), BOARD_Y + 50.f, hole_z(c), "MISS", PAPP_RGB565(255, 90, 80));
        if (playing)
            g_combo = 0;
        return;
    }
    mole_t *m = &g_mole[r][c];
    float x = hole_x(r), z = hole_z(c);
    m->state = M_HIT;
    m->t = 0;
    add_tapfx(sx, sy, true);
    burst(x - 8.f, mole_y(m) + MOLE_TOP, z, m->gold ? 14 : 8, m->gold ? 0xFFD040 : 0xFFF0A0, 1.f);
    g_shake = 0.12f;
    sfx(240.f, 80.f, 130, WAVE_SQUARE, 0.3f);
    sfx(1500.f, 500.f, 60, WAVE_NOISE, 0.18f);
    if (!playing)
        return;
    g_combo++;
    g_hits++;
    int mult = 1 + (g_combo >= 15 ? 3 : g_combo / 5);
    int pts = (m->gold ? 50 : 10) * mult;
    g_score += pts;
    char t[16];
    snprintf(t, sizeof(t), "+%d", pts);
    add_popup(x, BOARD_Y + 95.f, z, t, m->gold ? PAPP_RGB565(255, 220, 60) : 0xFFFF);
    if (m->gold) {
        sfx_at(880.f, 880.f, 70, WAVE_SQUARE, 0.14f, 60);
        sfx_at(1175.f, 1175.f, 70, WAVE_SQUARE, 0.14f, 130);
        sfx_at(1760.f, 1760.f, 120, WAVE_SQUARE, 0.14f, 200);
    }
    if (g_combo == 5 || g_combo == 10 || g_combo == 15)
        sfx_at(660.f, 1320.f, 150, WAVE_TRI, 0.16f, 80);
}

static void update_fx(float dt)
{
    for (int i = 0; i < MAX_SPARKS; i++) {
        spark_t *s = &g_spark[i];
        if (!s->alive)
            continue;
        s->life -= dt;
        s->v[1] -= 650.f * dt;
        for (int k = 0; k < 3; k++)
            s->p[k] += s->v[k] * dt;
        s->rot += 600.f * dt;
        if (s->life <= 0)
            s->alive = false;
    }
    for (int i = 0; i < MAX_POPUPS; i++)
        if (g_popup[i].life > 0) {
            g_popup[i].life -= dt;
            g_popup[i].p[1] += 50.f * dt;
        }
    for (int i = 0; i < MAX_TAPS; i++)
        if (g_tapfx[i].life > 0)
            g_tapfx[i].life -= dt;
    if (g_shake > 0)
        g_shake -= dt;
}

/* the computer plays: tap the mole that will hide soonest, after a human-ish pause */
static float s_auto_wait;
static void auto_play(const e3d_camera *cam, float dt, bool playing)
{
    s_auto_wait -= dt;
    if (s_auto_wait > 0)
        return;
    int br = -1, bc = -1;
    float best = 1e9f;
    for (int r = 0; r < GRID; r++)
        for (int c = 0; c < GRID; c++) {
            mole_t *m = &g_mole[r][c];
            if (!hittable(m) || m->state == M_RISE)
                continue;
            float left = m->state == M_UP ? m->t : 0.f;
            if (left < best) {
                best = left;
                br = r;
                bc = c;
            }
        }
    if (br < 0)
        return;
    mole_t *m = &g_mole[br][bc];
    float p[3] = { hole_x(br), mole_y(m) + MOLE_TOP * 0.6f, hole_z(bc) }, x, y;
    if (project(cam, p, &x, &y))
        whack(cam, x + (frand() - 0.5f) * 8.f, y + (frand() - 0.5f) * 8.f, playing);
    s_auto_wait = 0.25f + frand() * 0.35f;
}

/* ── Input ───────────────────────────────────────────────────────────────── */
#define MAX_TOUCH 5

/* The pause button, left of the exit button (shown during a round). */
#define PAUSE_X    (EXIT_X - EXIT_W - 10)

static bool in_box(float x, float y, int bx, int by, int bw, int bh, int pad)
{
    return x >= (float)(bx - pad) && x < (float)(bx + bw + pad) && y >= (float)(by - pad) && y < (float)(by + bh + pad);
}

typedef struct {
    bool  start, quit, pause;
    uint32_t btn;                /* buttons pressed this frame */
    int   ntaps;                 /* new fingers down this frame */
    float tx[MAX_TOUCH], ty[MAX_TOUCH];
} input_t;

static uint32_t s_prev_btn;
static int s_touch_n;
static float s_touch_x[MAX_TOUCH], s_touch_y[MAX_TOUCH];

/* pause_btn: the pause button is on screen (taps on it pause, never whack) */
static input_t read_input(papp_surface_t *surf, bool pause_btn)
{
    input_t in = { 0 };
    papp_gamepad_t pad = { 0 };
    uint32_t held = papp_input_gamepad(0, &pad) ? pad.buttons : 0;
    uint32_t press = held & ~s_prev_btn;
    s_prev_btn = held;
    in.btn = press;   /* B: exit, or resume in the pause menu (the caller decides) */
    if (press & (PAPP_BTN_START | PAPP_BTN_SELECT | PAPP_BTN_A))
        in.start = true;

    /* touch: a finger that was not down last frame is a tap. The order of the points may
     * change between frames, so a point counts as new when no finger was near it before. */
    papp_touch_point_t tp[MAX_TOUCH];
    int n = papp_disp_touch(surf, tp, MAX_TOUCH);
    if (n < 0)
        n = 0;
    for (int i = 0; i < n; i++) {
        float x = (float)tp[i].x, y = (float)tp[i].y;
        bool seen = false;
        for (int k = 0; k < s_touch_n && !seen; k++) {
            float dx = x - s_touch_x[k], dy = y - s_touch_y[k];
            seen = dx * dx + dy * dy < 30.f * 30.f;
        }
        if (!seen && x >= EXIT_X - EXIT_PAD && y >= EXIT_Y - EXIT_PAD) {
            in.quit = true;      /* the exit button */
            continue;
        }
        if (!seen && pause_btn && in_box(x, y, PAUSE_X, EXIT_Y, EXIT_W, EXIT_H, EXIT_PAD)) {
            in.pause = true;
            continue;
        }
        if (!seen) {
            in.tx[in.ntaps] = x;
            in.ty[in.ntaps] = y;
            in.ntaps++;
        }
    }
    for (int i = 0; i < n; i++) {
        s_touch_x[i] = (float)tp[i].x;
        s_touch_y[i] = (float)tp[i].y;
    }
    s_touch_n = n;
    if (in.ntaps)
        in.start = true;
    return in;
}

/* ── Drawing ─────────────────────────────────────────────────────────────── */
static void draw_mesh(e3d_t *e, const e3d_mesh *mesh, const e3d_mat *m, int32_t rgb, uint32_t flags)
{
    e3d_object o;
    e3d_object_init(&o, mesh);
    o.m = *m;
    o.color = rgb;
    o.flags = flags;
    e3d_draw(e, &o);
}

static void draw_scene(e3d_t *e)
{
    e3d_object o;
    e3d_object_init(&o, m_ground);
    o.flags = E3D_FLOOR;
    e3d_draw(e, &o);

    e3d_mat m;
    e3d_identity(&m);
    for (int r = 0; r < GRID; r++)
        draw_mesh(e, m_board[r], &m, -1, E3D_NO_SHADOW);
    draw_mesh(e, m_frame, &m, -1, E3D_DOUBLE_SIDED);

    for (int r = 0; r < GRID; r++)
        for (int c = 0; c < GRID; c++) {
            mole_t *ml = &g_mole[r][c];
            if (ml->state == M_DOWN)
                continue;
            e3d_mat place, sq;
            e3d_move(&place, hole_x(r), mole_y(ml), hole_z(c));
            if (ml->state == M_HIT) {
                /* squashed flat by the blow, springing back a little */
                float u = fminf(1.f, ml->t / 0.28f);
                float s = 0.55f + 0.2f * u;
                e3d_scale(&sq, 1.f + (1.f - s) * 0.6f, s, 1.f + (1.f - s) * 0.6f);
            } else {
                /* a little wobble while it is up */
                float wob = ml->state == M_UP ? 6.f * sinf(g_t * 9.f + (float)(r * 7 + c)) : 0;
                e3d_rotate(&sq, wob, 0, 0);
            }
            e3d_mul(&place, &sq);
            draw_mesh(e, ml->gold ? m_gold : m_mole, &place, -1, E3D_NO_SHADOW);
        }

    for (int i = 0; i < MAX_SPARKS; i++) {
        spark_t *s = &g_spark[i];
        if (!s->alive)
            continue;
        e3d_mat mv, rr;
        e3d_move(&mv, s->p[0], s->p[1], s->p[2]);
        e3d_rotate(&rr, s->rot, s->rot * 0.7f, 0);
        e3d_mul(&mv, &rr);
        draw_mesh(e, m_spark, &mv, s->color, E3D_NO_SHADOW | E3D_UNLIT);
    }
}

static void text_sh(uint16_t *px, int stride, int x, int y, const char *s, uint16_t col, int scale)
{
    e3d_text(px, stride, W, H, x + scale, y + scale, s, 0x0000, scale);
    e3d_text(px, stride, W, H, x, y, s, col, scale);
}

static void text_c(uint16_t *px, int stride, int y, const char *s, uint16_t col, int scale)
{
    int w = (int)strlen(s) * 6 * scale - scale;
    text_sh(px, stride, (W - w) / 2, y, s, col, scale);
}

static void dim(uint16_t *px, int stride, int y0, int y1)
{
    for (int y = y0; y < y1; y++)
        for (int x = 0; x < W; x++) {
            uint16_t c = px[y * stride + x];
            px[y * stride + x] = (uint16_t)((c >> 1) & 0x7BEF);
        }
}

/* A ring of radius r and thickness th round (cx, cy). */
static void ring(uint16_t *px, int stride, float cx, float cy, float r, float th, uint16_t col)
{
    int x0 = (int)(cx - r - 1), x1 = (int)(cx + r + 1), y0 = (int)(cy - r - 1), y1 = (int)(cy + r + 1);
    float ri = (r - th) * (r - th), ro = r * r;
    for (int y = y0 < 0 ? 0 : y0; y <= y1 && y < H; y++)
        for (int x = x0 < 0 ? 0 : x0; x <= x1 && x < W; x++) {
            float dx = (float)x + 0.5f - cx, dy = (float)y + 0.5f - cy, d = dx * dx + dy * dy;
            if (d >= ri && d <= ro)
                px[y * stride + x] = col;
        }
}

/* A dark box with a light border (its corners cut), as the buttons are drawn. */
static void box(uint16_t *px, int stride, int bx, int by, int bw, int bh, uint16_t edge)
{
    for (int y = by; y < by + bh; y++)
        for (int x = bx; x < bx + bw; x++) {
            bool border = y == by || y == by + bh - 1 || x == bx || x == bx + bw - 1;
            bool corner = (y == by || y == by + bh - 1) && (x == bx || x == bx + bw - 1);
            if (corner)
                continue;
            uint16_t c = px[y * stride + x];
            px[y * stride + x] = border ? edge : (uint16_t)((c >> 2) & 0x39E7);   /* a quarter as bright */
        }
}

/* The exit button: a box with an X. */
static void draw_exit(uint16_t *px, int stride)
{
    box(px, stride, EXIT_X, EXIT_Y, EXIT_W, EXIT_H, PAPP_RGB565(230, 230, 230));
    e3d_text(px, stride, W, H, EXIT_X + (EXIT_W - 9) / 2, EXIT_Y + (EXIT_H - 14) / 2, "X",
             PAPP_RGB565(255, 110, 100), 2);
}

/* The pause button: a box with two bars. */
static void draw_pause_btn(uint16_t *px, int stride)
{
    box(px, stride, PAUSE_X, EXIT_Y, EXIT_W, EXIT_H, PAPP_RGB565(230, 230, 230));
    for (int y = EXIT_Y + 4; y < EXIT_Y + EXIT_H - 4; y++)
        for (int k = 0; k < 3; k++) {
            px[y * stride + PAUSE_X + 7 + k] = 0xFFFF;
            px[y * stride + PAUSE_X + 12 + k] = 0xFFFF;
        }
}

/* A menu row: a box the width of the row with its label in the middle; the selected
 * row has a yellow edge. */
static void button(uint16_t *px, int stride, int bx, int by, int bw, int bh, const char *s, bool sel)
{
    box(px, stride, bx, by, bw, bh, sel ? PAPP_RGB565(255, 220, 60) : PAPP_RGB565(200, 200, 200));
    int w = (int)strlen(s) * 12 - 2;
    text_sh(px, stride, bx + (bw - w) / 2, by + (bh - 14) / 2, s, sel ? PAPP_RGB565(255, 220, 60) : 0xFFFF, 2);
}

static const char *mode_label(void) { return g_fast ? "MODE: HIGH FPS" : "MODE: STANDARD"; }

/* The pause menu: rows to tap */
enum { PM_RESUME, PM_MODE, PM_SAVE, PM_SAVE_EXIT, PM_EXIT, PM_N };
#define PM_W 220
#define PM_H 24
#define PM_X ((W - PM_W) / 2)
static int g_psel;
static int pm_y(int i) { return 66 + i * (PM_H + 6); }

static int pm_hit(float x, float y)
{
    for (int i = 0; i < PM_N; i++)
        if (in_box(x, y, PM_X, pm_y(i), PM_W, PM_H, 2))
            return i;
    return -1;
}

static void draw_pause(uint16_t *px, int stride)
{
    static const char *const lab[PM_N] = { "RESUME", NULL, "SAVE GAME", "SAVE AND EXIT", "EXIT" };
    dim(px, stride, 0, H);
    text_c(px, stride, 32, "PAUSED", PAPP_RGB565(255, 220, 60), 3);
    for (int i = 0; i < PM_N; i++)
        button(px, stride, PM_X, pm_y(i), PM_W, PM_H, i == PM_MODE ? mode_label() : lab[i], i == g_psel);
}

/* The title's buttons: Continue (when a round is saved) and the mode */
#define TB_W      300
#define TB_H      22
#define TB_X      ((W - TB_W) / 2)
#define TB_CONT_Y 152
#define TB_MODE_Y 180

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

static void draw_hud(uint16_t *px, int stride, const e3d_camera *cam)
{
    char t[48];
    const uint16_t yellow = PAPP_RGB565(255, 220, 60);

    for (int i = 0; i < MAX_TAPS; i++) {
        tapfx_t *f = &g_tapfx[i];
        if (f->life <= 0)
            continue;
        float u = 1.f - f->life / 0.25f;   /* 0 .. 1 */
        if (f->hit) {
            ring(px, stride, f->x, f->y, 8.f + 22.f * u, 3.f, yellow);
            ring(px, stride, f->x, f->y, 4.f + 12.f * u, 2.f, 0xFFFF);
        } else
            ring(px, stride, f->x, f->y, 5.f + 10.f * u, 2.f, PAPP_RGB565(230, 230, 230));
    }

    for (int i = 0; i < MAX_POPUPS; i++) {
        popup_t *p = &g_popup[i];
        float sx, sy;
        if (p->life <= 0 || !project(cam, p->p, &sx, &sy))
            continue;
        int w = (int)strlen(p->text) * 12;
        text_sh(px, stride, (int)sx - w / 2, (int)sy, p->text, p->color, 2);
    }

    if (g_game == G_PLAY || g_game == G_PAUSE) {
        snprintf(t, sizeof(t), "SCORE %d", g_score);
        text_sh(px, stride, 6, 6, t, 0xFFFF, 2);
        int secs = (int)ceilf(g_time_left);
        snprintf(t, sizeof(t), "TIME %d", secs);
        text_sh(px, stride, W - 6 - (int)strlen(t) * 12, 6, t,
                secs <= 10 ? PAPP_RGB565(255, 80, 70) : 0xFFFF, 2);
        if (g_combo >= 5) {
            int mult = 1 + (g_combo >= 15 ? 3 : g_combo / 5);
            snprintf(t, sizeof(t), "COMBO X%d", mult);
            text_c(px, stride, 26, t, yellow, 2);
        }
        if (g_game == G_PAUSE)
            draw_pause(px, stride);
        else if (g_count > 0)
            text_c(px, stride, 100, g_count > 0.5f ? "READY" : "GO", yellow, 4);
    } else if (g_game == G_TITLE) {
        dim(px, stride, 36, 208);
        if (!title_logo(px, stride, W, H, 48, 4, logo, sizeof logo))
            text_c(px, stride, 48, "WHACK-A-MOLE", yellow, 4);
        text_c(px, stride, 86, "3D", 0xFFFF, 3);
        if (((int)(g_t * 2.f)) & 1)
            text_c(px, stride, 116, "TAP TO START", 0xFFFF, 2);
        snprintf(t, sizeof(t), "BEST %d", g_best);
        text_c(px, stride, 136, t, PAPP_RGB565(180, 220, 255), 1);
        if (g_has_save) {
            snprintf(t, sizeof(t), "CONTINUE  %d PTS  %d S", g_save_score, g_save_secs);
            button(px, stride, TB_X, TB_CONT_Y, TB_W, TB_H, t, false);
        }
        button(px, stride, TB_X, TB_MODE_Y, TB_W, TB_H, mode_label(), false);
        text_sh(px, stride, 4, H - 10, "TAP THE MOLES", 0xFFFF, 1);
    } else {
        dim(px, stride, 30, 180);
        text_c(px, stride, 40, "TIME UP", PAPP_RGB565(255, 90, 80), 4);
        snprintf(t, sizeof(t), "SCORE %d", g_score);
        text_c(px, stride, 80, t, 0xFFFF, 3);
        if (g_new_best)
            text_c(px, stride, 108, "NEW BEST", yellow, 2);
        else {
            snprintf(t, sizeof(t), "BEST %d", g_best);
            text_c(px, stride, 108, t, PAPP_RGB565(180, 220, 255), 2);
        }
        int acc = g_taps ? g_hits * 100 / g_taps : 0;
        snprintf(t, sizeof(t), "HITS %d   ESCAPED %d   ACCURACY %d%%", g_hits, g_escaped, acc);
        text_c(px, stride, 134, t, 0xFFFF, 1);
        if (g_over_t > 1.2f && (((int)(g_t * 2.f)) & 1))
            text_c(px, stride, 154, "TAP TO PLAY AGAIN", 0xFFFF, 1);
    }
    if (g_note_t > 0)
        text_c(px, stride, 216, g_note, 0xFFFF, 1);
}

/* The round ends: the best score, and a saved round is spent */
static void round_over(void)
{
    g_time_left = 0;
    g_game = G_OVER;
    g_over_t = 0;
    s_last_tick = -1;
    for (int r = 0; r < GRID; r++)   /* everyone ducks */
        for (int c = 0; c < GRID; c++)
            if (g_mole[r][c].state == M_RISE || g_mole[r][c].state == M_UP)
                g_mole[r][c].state = M_FALL;
    sfx_at(784.f, 784.f, 120, WAVE_SQUARE, 0.18f, 0);
    sfx_at(587.f, 587.f, 120, WAVE_SQUARE, 0.18f, 140);
    sfx_at(392.f, 300.f, 300, WAVE_SQUARE, 0.18f, 280);
    if (g_score > g_best) {
        g_best = g_score;
        g_new_best = true;
        best_save();
    }
    if (g_has_save) {
        remove(SAVE_PATH);
        g_has_save = false;
    }
    papp_log("whackamole: score %d, hits %d of %d taps, escaped %d\n", g_score, g_hits, g_taps, g_escaped);
}

static void start_round(void)
{
    reset_round();
    g_game = G_PLAY;
    sfx(500.f, 1000.f, 120, WAVE_TRI, 0.2f);
}

static void toggle_mode(e3d_t *e)
{
    g_fast = !g_fast;
    apply_quality(e);
    settings_save();
    sfx(600.f, 900.f, 60, WAVE_TRI, 0.14f);
}

/* The pause menu's input; returns false to exit the game */
static bool pause_input(const input_t *in, e3d_t *e)
{
    int act = -1;
    for (int i = 0; i < in->ntaps && act < 0; i++) {
        int r = pm_hit(in->tx[i], in->ty[i]);
        if (r >= 0)
            act = g_psel = r;
    }
    if (in->btn & PAPP_BTN_UP)
        g_psel = (g_psel + PM_N - 1) % PM_N;
    if (in->btn & PAPP_BTN_DOWN)
        g_psel = (g_psel + 1) % PM_N;
    if (g_psel == PM_MODE && (in->btn & (PAPP_BTN_LEFT | PAPP_BTN_RIGHT)))
        act = PM_MODE;
    if (in->btn & PAPP_BTN_A)
        act = g_psel;
    if (in->btn & (PAPP_BTN_B | PAPP_BTN_START))
        act = PM_RESUME;
    switch (act) {
    case PM_RESUME:
        g_game = G_PLAY;
        g_count = COUNT_S;
        sfx(500.f, 1000.f, 120, WAVE_TRI, 0.2f);
        break;
    case PM_MODE:
        toggle_mode(e);
        break;
    case PM_SAVE:
    case PM_SAVE_EXIT: {
        bool ok = save_round();
        note(ok ? "GAME SAVED" : "COULD NOT SAVE");
        if (ok && act == PM_SAVE_EXIT)
            return false;
        break;
    }
    case PM_EXIT:
        return false;
    default:
        break;
    }
    return true;
}

/* ── Main ────────────────────────────────────────────────────────────────── */
int main(int argc, char **argv)
{
    bool hifps = false, savetest = false, cont = false;
    for (int i = 1; i < argc; i++) {
        if (!strcmp(argv[i], "auto"))
            g_auto = true;
        else if (!strcmp(argv[i], "fps"))
            g_show_fps = true;
        else if (!strcmp(argv[i], "hifps"))
            hifps = true;
        else if (!strcmp(argv[i], "savetest"))
            savetest = g_auto = true;
        else if (!strcmp(argv[i], "continue"))
            cont = true;
    }
    srand((unsigned)papp_time_us());

    papp_surface_cfg_t cfg = { .width = W, .height = H, .format = PAPP_PIXFMT_RGB565,
                               .scale = PAPP_SCALE_FIT_ASPECT, .buffers = 2 };
    papp_surface_t *surf = papp_disp_surface_create(&cfg);
    e3d_t *e = e3d_create(W, H, 2);
    /* the lawn the camera sees (x about 290..1120, z +-750), in the same 110 x 140 tiles
     * as a 20 x 20 floor over -400..1800 x -1400..1400: triangles far off screen would
     * each take the engine's slow clipping path */
    m_ground = e3d_mesh_floor(40, -840, 1360, 840, 0, 12, 0x4C9A34, 0x3F862B);
    bool boards = true;
    for (int r = 0; r < GRID; r++)
        boards = (m_board[r] = make_board(r)) && boards;
    m_frame = make_frame();
    m_mole = make_mole(0x7A5030u, 0xE8A0A0u, MOLE_S);
    m_gold = make_mole(0xF0B828u, 0xFFE070u, MOLE_S);
    m_spark = make_spark();
    if (!surf || !e || !m_ground || !boards || !m_frame || !m_mole || !m_gold || !m_spark) {
        papp_log("whackamole: out of memory\n");
        return 1;
    }

    e3d_set_focal(e, FOCAL);
    /* the lawn fills the whole view: no sky to draw */
    *e3d_light_get(e) = (e3d_light){ .pos = { CX - 250, 900, -420 }, .r = 255, .g = 248, .b = 230 };
    e3d_params *par = e3d_params_get(e);
    par->ambient = 0.42f;
    par->specular = 0.45f;
    par->shininess = 16;
    par->shadows = true;
    par->shadow_y = 1.f;
    par->shadow_dark = 0.55f;
    par->clear_rgb565 = PAPP_RGB565(110, 170, 225);
    settings_load();
    if (hifps)
        g_fast = true;   /* for this run only */
    apply_quality(e);

    /* sound */
    g_snd_lock = papp_mutex_create(false);
    papp_audio_cfg_t acfg = { .rate = SR, .channels = 1, .format = PAPP_AUDIO_S16, .latency_ms = 60 };
    g_snd = g_snd_lock ? papp_audio_open(&acfg) : NULL;
    papp_thread_cfg_t tcfg = { .name = "wm_audio", .stack_size = 4096, .prio = PAPP_PRIO_HIGH, .core = 1 };
    papp_thread_t *aud = g_snd ? papp_thread_create(audio_main, NULL, &tcfg) : NULL;
    if (g_snd && !aud) {
        papp_audio_close(g_snd);
        g_snd = NULL;
    }

    best_load();
    save_peek();
    reset_round();
    if (g_auto)
        g_game = G_PLAY;
    if (cont)
        load_round();

    e3d_camera *cam = e3d_cam(e);
    int64_t last = papp_time_us(), perf_t0 = last;
    int perf_n = 0, perf_geom = 0, perf_raster = 0;
    float play_s = 0;   /* seconds of play, for `savetest` */
    while (!papp_exit_requested()) {
        int64_t now = papp_time_us();
        float dt = (float)(now - last) * 1e-6f;
        last = now;
        if (dt > 0.05f)
            dt = 0.05f;
        g_t += dt;

        /* the camera (the taps are picked against this view, before the shake) */
        cam->pos[0] = CAM_X;
        cam->pos[1] = CAM_Y;
        cam->pos[2] = 0;
        {
            float d[3] = { CX + 20.f - cam->pos[0], BOARD_Y + 25.f - cam->pos[1], 0 };
            cam->heading = 0;
            cam->pitch = atan2f(d[1], d[0]) * 57.29578f;
            cam->tilt = 0;
        }

        input_t in = read_input(surf, g_game == G_PLAY);
        /* B exits, except in the pause menu, where it resumes */
        if (in.quit || ((in.btn & PAPP_BTN_B) && g_game != G_PAUSE))
            break;
        if (g_note_t > 0)
            g_note_t -= dt;

        bool frozen = false;   /* paused, or "READY": the moles wait */
        if (g_game == G_PLAY && (in.pause || (in.btn & PAPP_BTN_START))) {
            g_game = G_PAUSE;
            g_psel = PM_RESUME;
            sfx(700.f, 400.f, 80, WAVE_TRI, 0.14f);
            frozen = true;
        } else if (g_game == G_PAUSE) {
            if (!pause_input(&in, e))
                break;
            frozen = true;
        } else if (g_game == G_PLAY && g_count > 0) {
            g_count -= dt;
            frozen = true;
        } else if (g_game == G_PLAY) {
            if (g_auto)
                auto_play(cam, dt, true);
            for (int i = 0; i < in.ntaps; i++)
                whack(cam, in.tx[i], in.ty[i], true);
            g_time_left -= dt;
            play_s += dt;
            int secs = (int)ceilf(g_time_left);
            if (secs <= 5 && secs > 0 && secs != s_last_tick) {
                sfx(1000.f, 1000.f, 40, WAVE_SQUARE, 0.12f);
                s_last_tick = secs;
            }
            if (g_time_left <= 0)
                round_over();
            else if (savetest && play_s >= 10.f) {
                papp_log("whackamole: savetest %s\n", save_round() ? "saved" : "could not save");
                break;
            }
        } else if (g_game == G_TITLE) {
            /* attract: moles pop up and get whacked on their own */
            auto_play(cam, dt, false);
            /* a tap on a button, else anywhere: a new round */
            int act = 0;   /* 1 new round, 2 continue, 3 mode */
            for (int i = 0; i < in.ntaps && !act; i++) {
                if (g_has_save && in_box(in.tx[i], in.ty[i], TB_X, TB_CONT_Y, TB_W, TB_H, 2))
                    act = 2;
                else if (in_box(in.tx[i], in.ty[i], TB_X, TB_MODE_Y, TB_W, TB_H, 2))
                    act = 3;
                else
                    act = 1;
            }
            if (!act && (in.btn & PAPP_BTN_Y) && g_has_save)
                act = 2;
            if (!act && in.start)
                act = 1;
            if (act == 1)
                start_round();
            else if (act == 2) {
                if (load_round())
                    sfx(500.f, 1000.f, 120, WAVE_TRI, 0.2f);
                else
                    note("THE SAVE IS DAMAGED");
            } else if (act == 3)
                toggle_mode(e);
        } else {
            g_over_t += dt;
            if ((g_over_t > 1.2f && in.start) || (g_auto && g_over_t > 3.f))
                start_round();
        }

        /* after time is up the last moles only go down */
        if (!frozen) {
            update_moles(dt, g_game == G_PLAY, g_game != G_OVER);
            if (g_game != G_PAUSE)
                update_fx(dt);
        } else if (g_game == G_PLAY)
            update_fx(dt);   /* "READY": the last sparks settle */

        /* a hit shakes the view a little */
        if (g_shake > 0) {
            float sh = g_shake * 30.f;
            cam->pos[1] += (frand() - 0.5f) * sh;
            cam->pos[2] += (frand() - 0.5f) * sh;
        }

        int stride;
        uint16_t *px = papp_disp_lock(surf, &stride);
        e3d_begin(e, px, stride);
        draw_scene(e);
        e3d_end(e);
        draw_hud(px, stride, cam);
        draw_exit(px, stride);
        if (g_game == G_PLAY)
            draw_pause_btn(px, stride);
        if (g_show_fps) {
            char t[16];
            snprintf(t, sizeof(t), "%d FPS", (int)(g_fps + 0.5f));
            text_sh(px, stride, 4, H - 10, t, 0xFFFF, 1);
        }

        /* the frame rate, on screen with `fps` and in the log every 5 s */
        const e3d_stats *st = e3d_get_stats(e);
        perf_n++;
        perf_geom += st->t_geom_us;
        perf_raster += st->t_raster_us;
        if (now - perf_t0 >= 5000000) {
            g_fps = (float)perf_n * 1e6f / (float)(now - perf_t0);
            papp_log("whackamole: %.1f fps, objs %d, tris %d/%d, shadow %d, geom %d us, raster %d us\n", g_fps,
                     st->objects, st->tris_drawn, st->tris_in, st->shadow_tris, perf_geom / perf_n,
                     perf_raster / perf_n);
            perf_t0 = now;
            perf_n = perf_geom = perf_raster = 0;
        }
        papp_disp_present(surf);
    }

    if (aud) {
        g_snd_quit = true;
        papp_thread_join(aud, 1000, NULL);
    }
    if (g_snd)
        papp_audio_close(g_snd);
    if (g_snd_lock)
        papp_mutex_destroy(g_snd_lock);
    e3d_destroy(e);
    e3d_mesh_free(m_ground);
    for (int r = 0; r < GRID; r++)
        e3d_mesh_free(m_board[r]);
    e3d_mesh_free(m_frame);
    e3d_mesh_free(m_mole);
    e3d_mesh_free(m_gold);
    e3d_mesh_free(m_spark);
    papp_disp_surface_destroy(surf);
    return 0;
}
