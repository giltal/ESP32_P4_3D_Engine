/*
 * Space Karting: the tracks.
 *
 * A track is a canyon whose centre line z(x) and half width are sums of sines with whole
 * waves per lap, so it repeats every LOOP_L metres along x without a seam: a lap is one
 * period, and every position is kept in [0, LOOP_L). The canyon is cut into NCH chunks of
 * 32 m; each has a floor mesh (the floor layer: shadows fall on it), a wall mesh and, in
 * tunnels, a glow mesh (neon, unlit), in two levels of detail.
 *
 * Features come from the track's table (feat_t), placed by chunk:
 *   FT_TUNNEL  a tube (TUN_HW x TUN_H) over n chunks; the chunk before it is a flared mouth
 *   FT_RINGS   n boost hoops 14 m apart (a "colour tunnel"): fly through one = a short boost
 *   FT_PODS    a row of bonus pods across the canyon
 *   FT_LASER   three beams across the canyon that switch on and off in turn (never all three)
 *   FT_DOORS   blast doors in a tunnel that open and close
 *   FT_ARCH    a stone arch (fly under it)
 *   FT_VENT    an updraft from a floor vent that lifts karts
 * Moving things depend only on the race clock, so every console sees them alike.
 *
 * A new track = a new entry in k_tracks[].
 */
#include "sk.h"

#include <stdio.h>

/* ── The tracks ──────────────────────────────────────────────────────────── */
static const feat_t k_feat_redrock[] = {
    { FT_PODS, 9, 5, 0, 0 },      { FT_RINGS, 18, 7, 0, 12.f },  { FT_TUNNEL, 28, 8, 0, 0 },
    { FT_DOORS, 32, 1, 3.2f, 0 }, { FT_PODS, 40, 5, 0, 0 },      { FT_VENT, 46, 1, -9.f, 0 },
    { FT_VENT, 47, 1, 9.f, 0 },   { FT_LASER, 53, 1, 2.4f, 0 },  { FT_ARCH, 61, 1, 0, 0 },
    { FT_PODS, 68, 5, 0, 0 },     { FT_TUNNEL, 76, 6, 0, 0 },    { FT_RINGS, 78, 5, 0, 9.f },
    { FT_RINGS, 88, 6, -6.f, 22.f }, { FT_ARCH, 95, 1, 0, 0 },   { FT_PODS, 101, 5, 0, 0 },
    { FT_LASER, 110, 1, 2.0f, 0 }, { FT_VENT, 116, 1, 0, 0 },    { FT_PODS, 121, 5, 0, 0 },
};
static const feat_t k_feat_neon[] = {
    { FT_PODS, 8, 5, 0, 0 },      { FT_TUNNEL, 16, 10, 0, 0 },   { FT_RINGS, 18, 8, 0, 9.f },
    { FT_DOORS, 24, 1, 2.6f, 0 }, { FT_PODS, 32, 5, 0, 0 },      { FT_LASER, 40, 1, 2.2f, 0 },
    { FT_ARCH, 47, 1, 0, 0 },     { FT_VENT, 52, 1, 6.f, 0 },    { FT_RINGS, 56, 6, 5.f, 26.f },
    { FT_PODS, 64, 5, 0, 0 },     { FT_TUNNEL, 72, 7, 0, 0 },    { FT_DOORS, 74, 1, 2.0f, 0 },
    { FT_DOORS, 77, 1, 2.8f, 0 }, { FT_PODS, 88, 5, 0, 0 },      { FT_LASER, 96, 1, 1.8f, 0 },
    { FT_TUNNEL, 104, 5, 0, 0 },  { FT_RINGS, 105, 4, 0, 9.f },  { FT_PODS, 116, 5, 0, 0 },
    { FT_VENT, 122, 1, -8.f, 0 },
};

const track_def_t k_tracks[] = {
    { .name = "REDROCK RUN",
      .zc_amp = { 70.f, 30.f, 14.f, 4.f }, .zc_ph = { 0.4f, 1.9f, 4.0f, 2.2f }, .zc_k = { 2, 5, 9, 19 },
      .hw0 = 30.f, .hw_amp = { 8.f, 5.f }, .hw_ph = { 0.7f, 2.9f }, .hw_k = { 7, 15 },
      .band = { 0x7A3420, 0x9C4628, 0xBC6438, 0xCF8450, 0xB45C36, 0xD8A068 },
      .scree = { 0xA46A44, 0x9C6440 }, .sand = { 0xCCA070, 0xC29466 }, .river = { 0x3A6E8C, 0x44789A },
      .sky_top = 0x2C5CB0, .sky_hz = 0xD4D8DC, .mesa = 0xA87460, .fog = 0xE2C4A6,
      .tun_wall = 0x4A505C, .tun_floor = 0x30343C, .tun_glow = 0x30E8FF,
      .feats = k_feat_redrock, .nfeat = (int)(sizeof(k_feat_redrock) / sizeof(k_feat_redrock[0])) },
    { .name = "NEON RIFT",
      .zc_amp = { 60.f, 36.f, 12.f, 5.f }, .zc_ph = { 2.1f, 0.3f, 1.2f, 3.3f }, .zc_k = { 3, 4, 11, 17 },
      .hw0 = 29.f, .hw_amp = { 7.f, 5.f }, .hw_ph = { 1.5f, 0.2f }, .hw_k = { 5, 13 },
      .band = { 0x3A2A4A, 0x4E3460, 0x6A4278, 0x80508A, 0x5E3C70, 0x9A70A8 },
      .scree = { 0x4A3A58, 0x443452 }, .sand = { 0x6A5A7A, 0x625272 }, .river = { 0x20B0C0, 0x28C0D0 },
      .sky_top = 0x140C38, .sky_hz = 0xE07858, .mesa = 0x3A2448, .fog = 0x8A5A88,
      .tun_wall = 0x2A2E3A, .tun_floor = 0x1C1E26, .tun_glow = 0xFF40D0,
      .feats = k_feat_neon, .nfeat = (int)(sizeof(k_feat_neon) / sizeof(k_feat_neon[0])) },
};
const int k_ntracks = (int)(sizeof(k_tracks) / sizeof(k_tracks[0]));
const track_def_t *g_trk = &k_tracks[0];
track_rt_t g_tr;
const float k_laser_y[LASER_YS] = { 6.f, 18.f, 31.f };
float g_view_d = 440.f;

/* ── Shape ───────────────────────────────────────────────────────────────── */
void trk_canyon(float x, float *zc, float *hw, float *nx, float *nz)
{
    const track_def_t *t = g_trk;
    const float w = PI2 / LOOP_L;
    if (zc) {
        float z = 0;
        for (int i = 0; i < 4; i++)
            z += t->zc_amp[i] * sinf((float)t->zc_k[i] * w * x + t->zc_ph[i]);
        *zc = z;
    }
    if (hw)
        *hw = t->hw0 + t->hw_amp[0] * sinf((float)t->hw_k[0] * w * x + t->hw_ph[0]) +
              t->hw_amp[1] * sinf((float)t->hw_k[1] * w * x + t->hw_ph[1]);
    if (nx || nz) {
        float s = 0;
        for (int i = 0; i < 4; i++)
            s += t->zc_amp[i] * (float)t->zc_k[i] * w * cosf((float)t->zc_k[i] * w * x + t->zc_ph[i]);
        float q = 1.f / sqrtf(1.f + s * s);
        if (nx)
            *nx = -s * q;
        if (nz)
            *nz = q;
    }
}
float trk_dir(float x)
{
    float nx, nz;
    trk_canyon(x, NULL, NULL, &nx, &nz);
    return atan2f(-nx, nz);
}
float trk_z(float x, float lat)
{
    float zc, nz;
    trk_canyon(x, &zc, NULL, NULL, &nz);
    return zc + lat / nz;
}
float trk_lat(float x, float z, float *hw)
{
    float zc, nz;
    trk_canyon(x, &zc, hw, NULL, &nz);
    return (z - zc) * nz;
}

static float smooth(float t)
{
    t = clampf(t, 0, 1);
    return t * t * (3.f - 2.f * t);
}

/* the tube's (or the mouth's) cross-section at x: floor half width, lean, top */
static void bell_at(float x, int c, float *w, float *lean, float *top)
{
    float hw;
    trk_canyon(x, NULL, &hw, NULL, NULL);
    if (g_tr.chunk_kind[c] == CK_TUBE) {
        *w = TUN_HW;
        *lean = 0;
        *top = TUN_H;
        return;
    }
    float s = smooth((x - (float)c * CH_LEN) / CH_LEN);
    *w = hw + (TUN_HW - hw) * s;
    *lean = LEAN * (1.f - s);
    *top = CEIL + 2.f + (TUN_H - CEIL - 2.f) * s;
}

static int chunk_of(float x) { return ((int)floorf(wrap_pos(x) / CH_LEN)) % NCH; }

void trk_env(float x, env_t *e)
{
    x = wrap_pos(x);
    int c = chunk_of(x);
    int k = g_tr.chunk_kind[c];
    e->kind = k;
    e->ymin = FLOOR_Y;
    if (k == CK_OPEN) {
        float hw;
        trk_canyon(x, NULL, &hw, NULL, NULL);
        e->lat0 = hw - KART_HALF;
        e->lean = LEAN;
        e->ymax = CEIL;
        return;
    }
    float w, lean, top;
    bell_at(x, c, &w, &lean, &top);
    e->lat0 = w - KART_HALF;
    e->lean = lean;
    e->ymax = top - 1.8f;
}

bool trk_in_tunnel(float x) { return g_tr.chunk_kind[chunk_of(x)] == CK_TUBE; }

bool trk_laser_on(const laser_t *l, int i, float t)
{
    float u = t / l->period + l->phase - (float)i / 3.f;
    u -= floorf(u);
    return u < 0.62f;
}
float trk_door_gap(const door_t *d, float t)
{
    float s = 0.5f + 0.5f * sinf(PI2 * t / d->period + d->phase);
    return 4.f + 9.5f * s;
}

/* ── Features ────────────────────────────────────────────────────────────── */
static uint32_t s_rng = 0xC0FFEEu;
static float rnd(void)
{
    s_rng = s_rng * 1664525u + 1013904223u;
    return (float)(s_rng >> 8) * (1.f / 16777216.f);
}

static void place_features(void)
{
    memset(&g_tr, 0, sizeof(g_tr));
    s_rng = 0xC0FFEEu;
    for (int i = 0; i < g_trk->nfeat; i++) {
        const feat_t *f = &g_trk->feats[i];
        float xc = ((float)f->c0 + 0.5f) * CH_LEN;
        switch (f->type) {
        case FT_TUNNEL:
            if (g_tr.ntun < MAX_TUN) {
                g_tr.tun[g_tr.ntun].x0 = (float)f->c0 * CH_LEN;
                g_tr.tun[g_tr.ntun].x1 = (float)(f->c0 + f->n) * CH_LEN;
                g_tr.ntun++;
            }
            for (int c = f->c0; c < f->c0 + f->n; c++)
                g_tr.chunk_kind[(c + NCH) % NCH] = CK_TUBE;
            g_tr.chunk_kind[(f->c0 - 1 + NCH) % NCH] = CK_MOUTH;
            break;
        case FT_RINGS:
            for (int k = 0; k < f->n && g_tr.nring < MAX_RING; k++) {
                ring_t *r = &g_tr.ring[g_tr.nring++];
                r->x = (float)f->c0 * CH_LEN + 6.f + 14.f * (float)k;
                r->lat = f->a + 3.f * sinf((float)k * 0.9f);
                r->y = f->b + 2.f * sinf((float)k * 0.7f + 1.f);
                r->r = 5.5f;
                r->z = trk_z(r->x, r->lat);
                r->chunk = chunk_of(r->x);
            }
            break;
        case FT_PODS:
            for (int k = 0; k < f->n && g_tr.npod < MAX_POD; k++) {
                pod_t *p = &g_tr.pod[g_tr.npod++];
                float hw;
                p->x = xc;
                trk_canyon(xc, NULL, &hw, NULL, NULL);
                p->lat = (-0.6f + 1.2f * (float)k / (float)(f->n - 1)) * (hw - 4.f);
                p->y = (k & 1) ? 15.f + 6.f * rnd() : 5.f + 3.f * rnd();
                p->z = trk_z(p->x, p->lat);
            }
            break;
        case FT_LASER:
            if (g_tr.nlaser < MAX_LASER) {
                laser_t *l = &g_tr.laser[g_tr.nlaser++];
                l->x = xc;
                l->z = trk_z(xc, 0);
                l->period = f->a;
                l->phase = rnd();
                trk_canyon(xc, NULL, &l->hw, NULL, NULL);
            }
            break;
        case FT_DOORS:
            if (g_tr.ndoor < MAX_DOOR) {
                door_t *d = &g_tr.door[g_tr.ndoor++];
                d->x = xc;
                d->z = trk_z(xc, 0);
                d->period = f->a;
                d->phase = rnd() * PI2;
            }
            break;
        case FT_ARCH:
            if (g_tr.narch < MAX_ARCH) {
                arch_t *a = &g_tr.arch[g_tr.narch++];
                a->x = xc;
                trk_canyon(xc, &a->z, &a->hw, &a->nx, &a->nz);
                a->chunk = f->c0;
            }
            break;
        case FT_VENT:
            if (g_tr.nvent < MAX_VENT) {
                vent_t *v = &g_tr.vent[g_tr.nvent++];
                v->x = xc;
                v->lat = f->a;
                v->z = trk_z(xc, f->a);
            }
            break;
        }
    }
}

/* ── Meshes ──────────────────────────────────────────────────────────────── */
static const float k_rows[NROWS] = { 0, 7, 16, 27, 39, 51, 64 };
#define ARCH_T 7.f
float arch_yb(float u) { return 22.f + 12.f * (1.f - u * u); }
static float arch_yt(float u) { return 40.f + 4.f * (1.f - u * u); }
static float arch_span(float hw) { return hw + 30.f * LEAN; }

static float hn(int j, int r, int s)
{
    uint32_t u = (uint32_t)(((j % NSTA) + NSTA) % NSTA) * 73856093u ^ (uint32_t)r * 19349663u ^ (uint32_t)(s + 2) * 83492791u;
    u ^= u >> 13;
    u *= 0x5bd1e995u;
    u ^= u >> 15;
    return (float)(u & 0xFFFF) / 32767.5f - 1.f;
}

static void wall_pt(int j, int r, int s, float out[3])
{
    if (j % SEG == 0 && r % 3 != 0) {
        int r0 = r < 3 ? 0 : 3, r1 = r0 + 3;
        float a[3], b[3];
        wall_pt(j, r0, s, a);
        wall_pt(j, r1, s, b);
        float t = (k_rows[r] - k_rows[r0]) / (k_rows[r1] - k_rows[r0]);
        for (int k = 0; k < 3; k++)
            out[k] = a[k] + (b[k] - a[k]) * t;
        return;
    }
    float x = (float)j * STA, zc, hw, nx, nz;
    trk_canyon(x, &zc, &hw, &nx, &nz);
    float y = k_rows[r];
    float bulge = r ? 1.6f * sinf(PI2 * 50.f * (float)j / (float)NSTA + (float)r * 0.9f + (float)s * 2.1f) : 0.f;
    float d = (float)s * (hw + y * LEAN + hn(j, r, s) * (r ? 1.8f : 0.5f) + bulge);
    out[0] = x + nx * d;
    out[1] = y;
    out[2] = zc + nz * d;
}

static void b_arch(const arch_t *a, int K)
{
    float span = arch_span(a->hw), tx = a->nz, tz = -a->nx;
    int base = B_NV();
    for (int k = 0; k <= K; k++) {
        float u = -1.2f + 2.4f * (float)k / (float)K, d = u * span;
        float px = a->x + a->nx * d, pz = a->z + a->nz * d;
        for (int f = -1; f <= 1; f += 2) {
            float ox = tx * (float)f * ARCH_T * 0.5f, oz = tz * (float)f * ARCH_T * 0.5f;
            b_v(px + ox, arch_yb(u), pz + oz);
            b_v(px + ox, arch_yt(u), pz + oz);
        }
    }
#define AV(k, f, t) (base + (k) * 4 + (f) * 2 + (t))
    const uint32_t *band = g_trk->band;
    for (int k = 0; k < K; k++) {
        uint32_t side = (k & 1) ? band[2] : band[1];
        b_quad_out(AV(k, 0, 0), AV(k, 1, 0), AV(k + 1, 1, 0), AV(k + 1, 0, 0), band[0], 0, -1, 0);
        b_quad_out(AV(k, 0, 1), AV(k, 1, 1), AV(k + 1, 1, 1), AV(k + 1, 0, 1), band[5], 0, 1, 0);
        b_quad_out(AV(k, 0, 0), AV(k, 0, 1), AV(k + 1, 0, 1), AV(k + 1, 0, 0), side, -tx, 0, -tz);
        b_quad_out(AV(k, 1, 0), AV(k, 1, 1), AV(k + 1, 1, 1), AV(k + 1, 1, 0), side, tx, 0, tz);
    }
#undef AV
}

/* canyon walls of chunk c */
static void b_walls(int c, int lod)
{
    static const int rows_near[NROWS] = { 0, 1, 2, 3, 4, 5, 6 }, rows_far[3] = { 0, 3, 6 };
    const int *rows = lod ? rows_far : rows_near;
    int nr = lod ? 3 : NROWS, step = lod ? 2 : 1, ns = SEG / step + 1, j0 = c * SEG;
    for (int s = -1; s <= 1; s += 2) {
        int base = B_NV();
        for (int i = 0; i < ns; i++)
            for (int k = 0; k < nr; k++) {
                float p[3];
                wall_pt(j0 + i * step, rows[k], s, p);
                b_v(p[0], p[1], p[2]);
            }
        for (int i = 0; i + 1 < ns; i++)
            for (int k = 0; k + 1 < nr; k++) {
                int a = base + i * nr + k, b = a + nr;
                int band = (rows[k] + rows[k + 1]) / 2;
                if (band > NROWS - 2)
                    band = NROWS - 2;
                float vary = 0.98f + 0.04f * (hn(j0 + i * step, rows[k] + 20, s) * 0.5f + 0.5f);
                b_quad_out(a, b, b + 1, a + 1, shade_rgb(g_trk->band[band], vary), 0, 0, -(float)s);
            }
    }
    if (!lod) {
        s_rng = 0x9E3779B9u ^ (uint32_t)c * 2654435761u;
        for (int i = 0; i < 3; i++) {
            float x = ((float)c + rnd()) * CH_LEN, hw;
            trk_canyon(x, NULL, &hw, NULL, NULL);
            float lat = (rnd() < 0.5f ? -1.f : 1.f) * (hw - 1.5f - rnd() * 4.f);
            b_cone(x, 0, trk_z(x, lat), 1.2f + rnd() * 1.6f, 1.f + rnd() * 1.6f, 5, shade_rgb(g_trk->band[0], 1.1f), rnd() * 3.f);
        }
    }
    for (int i = 0; i < g_tr.narch; i++)
        if (g_tr.arch[i].chunk == c)
            b_arch(&g_tr.arch[i], lod ? 4 : 10);
    if (c == 0) {
        /* the start gantry: two towers on the walls and a chequered beam across */
        float x = 2.f, zc, hw, nx, nz;
        trk_canyon(x, &zc, &hw, &nx, &nz);
        float tx = nz, tz = -nx;
        for (int s = -1; s <= 1; s += 2) {
            float d = (float)s * (hw + 3.f);
            float px = x + nx * d, pz = zc + nz * d;
            b_box(px - 1.5f, 0, pz - 1.5f, px + 1.5f, CEIL + 9.f, pz + 1.5f, 0x505868);
        }
        int K = 12;
        for (int k = 0; k < K; k++)
            for (int r = 0; r < 2; r++) {
                float d0 = -(hw + 3.f) + 2.f * (hw + 3.f) * (float)k / (float)K, d1 = d0 + 2.f * (hw + 3.f) / (float)K;
                float y0 = CEIL + 3.f + 2.5f * (float)r, y1 = y0 + 2.5f;
                int v0 = b_v(x + nx * d0, y0, zc + nz * d0), v1 = b_v(x + nx * d1, y0, zc + nz * d1);
                int v2 = b_v(x + nx * d1, y1, zc + nz * d1), v3 = b_v(x + nx * d0, y1, zc + nz * d0);
                b_quad_out(v0, v1, v2, v3, ((k + r) & 1) ? 0x101010 : 0xF0F0F0, -tx, 0, -tz);
            }
    }
}

/* canyon floor: scree at the wall feet, sand, a stream down the middle; chunk 0 has the line */
static void b_floor(int c, int lod)
{
    int step = lod ? 2 : 1, ns = SEG / step + 1, j0 = c * SEG, np = lod ? 4 : 6;
    int base = B_NV();
    const track_def_t *t = g_trk;
    for (int i = 0; i < ns; i++) {
        int j = j0 + i * step;
        float x = (float)j * STA, zc, hw, nx, nz;
        trk_canyon(x, &zc, &hw, &nx, &nz);
        float rc = 0.3f * hw * sinf(PI2 * 17.f * (float)j / (float)NSTA), rv = 3.5f + 1.5f * sinf(PI2 * 41.f * (float)j / (float)NSTA);
        float dn[6] = { -(hw + 5.f), -0.62f * hw, rc - rv, rc + rv, 0.62f * hw, hw + 5.f };
        float df[4] = { -(hw + 5.f), rc - rv, rc + rv, hw + 5.f };
        const float *d = lod ? df : dn;
        for (int k = 0; k < np; k++)
            b_v(x + nx * d[k], 0, zc + nz * d[k]);
    }
    const uint32_t near_c[5][2] = { { t->scree[0], t->scree[1] }, { t->sand[0], t->sand[1] }, { t->river[0], t->river[1] },
                                    { t->sand[0], t->sand[1] }, { t->scree[0], t->scree[1] } };
    const uint32_t far_c[3][2] = { { t->sand[0], t->sand[1] }, { t->river[0], t->river[1] }, { t->sand[0], t->sand[1] } };
    for (int i = 0; i + 1 < ns; i++) {
        int par = ((j0 / step) + i) & 1;
        for (int k = 0; k + 1 < np; k++) {
            int a = base + i * np + k, b = a + np;
            b_quad_out(a, b, b + 1, a + 1, lod ? far_c[k][par] : near_c[k][par], 0, 1, 0);
        }
    }
    if (c == 0) {
        /* the chequered line, a hair above the floor */
        float zc, hw, nx, nz;
        int K = 16;
        for (int r = 0; r < 2; r++) {
            float x0 = 0.5f + 2.f * (float)r, x1 = x0 + 2.f;
            for (int k = 0; k < K; k++) {
                trk_canyon(x0, &zc, &hw, &nx, &nz);
                float d0 = -hw + 2.f * hw * (float)k / (float)K, d1 = d0 + 2.f * hw / (float)K;
                int v0 = b_v(x0 + nx * d0, 0.05f, zc + nz * d0), v1 = b_v(x0 + nx * d1, 0.05f, zc + nz * d1);
                int v2 = b_v(x1 + nx * d1, 0.05f, zc + nz * d1), v3 = b_v(x1 + nx * d0, 0.05f, zc + nz * d0);
                b_quad_out(v0, v1, v2, v3, ((k + r) & 1) ? 0x181818 : 0xF4F4F4, 0, 1, 0);
            }
        }
    }
}

/* the tube's outline at x: 6 points (lateral, height), floor left round to floor right */
static int tube_outline(float w, float lean, float top, float (*o)[2])
{
    float ch = 3.f;
    o[0][0] = -w;                      o[0][1] = 0;
    o[1][0] = -(w + (top - ch) * lean); o[1][1] = top - ch;
    o[2][0] = -(w + top * lean) + ch;  o[2][1] = top;
    o[3][0] = -o[2][0];                o[3][1] = top;
    o[4][0] = -o[1][0];                o[4][1] = top - ch;
    o[5][0] = w;                       o[5][1] = 0;
    return 6;
}

/* tube or mouth walls + ceiling of chunk c; glow = the neon strips and frames instead */
static void b_tube(int c, bool glow)
{
    const track_def_t *t = g_trk;
    int ns = SEG + 1, j0 = c * SEG, base = B_NV();
    float o[6][2];
    for (int i = 0; i < ns; i++) {
        float x = (float)(j0 + i) * STA, zc, nx, nz, w, lean, top;
        trk_canyon(x, &zc, NULL, &nx, &nz);
        bell_at(x, c, &w, &lean, &top);
        if (i == SEG && g_tr.chunk_kind[c] == CK_MOUTH) {   /* the mouth's end meets the tube exactly */
            w = TUN_HW;
            lean = 0;
            top = TUN_H;
        }
        tube_outline(w, lean, top, o);
        if (!glow) {
            for (int k = 0; k < 6; k++)
                b_v(x + nx * o[k][0], o[k][1], zc + nz * o[k][0]);
        } else {
            /* two neon strips under the ceiling corners, and a frame every 16 m */
            for (int s = 0; s < 2; s++) {
                int k = s ? 4 : 1;
                float in = s ? -0.3f : 0.3f;
                b_v(x + nx * (o[k][0] + in), o[k][1] - 0.6f, zc + nz * (o[k][0] + in));
                b_v(x + nx * (o[k][0] + in), o[k][1] + 0.4f, zc + nz * (o[k][0] + in));
            }
        }
    }
    if (!glow) {
        for (int i = 0; i + 1 < ns; i++)
            for (int k = 0; k < 5; k++) {
                int a = base + i * 6 + k, b = a + 6;
                float sh = ((j0 + i) & 1) ? 0.97f : 1.02f;
                uint32_t col = k == 2 ? shade_rgb(t->tun_wall, 0.8f * sh) : shade_rgb(t->tun_wall, sh);
                float mx = 0, my = 0, mz = 0;
                /* faces point inward: the inside point is the tube's middle */
                float x = (float)(j0 + i) * STA + 2.f, zc;
                trk_canyon(x, &zc, NULL, NULL, NULL);
                mx = x;
                my = o[2][1] * 0.45f;
                mz = zc;
                float ctr[3] = { mx, my, mz };
                /* b_tri turns faces away from ctr: give a point outside instead */
                float px = 0.5f * ((B_POS(a))[0] + (B_POS(b + 1))[0]), py = 0.5f * ((B_POS(a))[1] + (B_POS(b + 1))[1]),
                      pz = 0.5f * ((B_POS(a))[2] + (B_POS(b + 1))[2]);
                float out[3] = { 2.f * px - ctr[0], 2.f * py - ctr[1], 2.f * pz - ctr[2] };
                b_quad(a, b, b + 1, a + 1, col, out);
            }
        if (g_tr.chunk_kind[c] == CK_MOUTH) {
            /* the portal: from the mouth's first outline out to the canyon walls and up to the rim */
            int j = j0, ob = base;   /* the first station's 6 outline vertices */
            int wl[NROWS], wr[NROWS];
            for (int r = 0; r < NROWS; r++) {
                float p[3];
                wall_pt(j, r, -1, p);
                wl[r] = b_v(p[0], p[1], p[2]);
                wall_pt(j, r, 1, p);
                wr[r] = b_v(p[0], p[1], p[2]);
            }
            float x = (float)j * STA, nx, nz;
            trk_canyon(x, NULL, NULL, &nx, &nz);
            float fx = nz, fz = -nx;           /* along the canyon */
            uint32_t pc = shade_rgb(t->tun_wall, 1.15f);
            /* left: outline 0 and 1 against wall rows; the top band; right */
            b_quad_out(ob + 0, wl[0], wl[3], ob + 1, pc, -fx, 0, -fz);
            b_quad_out(ob + 1, wl[3], wl[6], ob + 2, pc, -fx, 0, -fz);
            b_quad_out(ob + 2, wl[6], wr[6], ob + 3, shade_rgb(pc, 0.9f), -fx, 0, -fz);
            b_quad_out(ob + 3, wr[6], wr[3], ob + 4, pc, -fx, 0, -fz);
            b_quad_out(ob + 4, wr[3], wr[0], ob + 5, pc, -fx, 0, -fz);
        }
    } else {
        for (int i = 0; i + 1 < ns; i++)
            for (int s = 0; s < 2; s++) {
                int a = base + i * 4 + s * 2, b = a + 4;
                float ctr[3] = { B_POS(a)[0], B_POS(a)[1] - 5.f, B_POS(a)[2] };
                b_quad(a, a + 1, b + 1, b, t->tun_glow, ctr);
            }
        /* frames: a thin neon band round the outline at the chunk's start and middle */
        for (int f = 0; f < 2; f++) {
            float x = (float)(j0 + f * SEG / 2) * STA + 0.1f, zc, nx, nz, w, lean, top;
            trk_canyon(x, &zc, NULL, &nx, &nz);
            bell_at(x, c, &w, &lean, &top);
            tube_outline(w - 0.2f, lean, top - 0.2f, o);
            float fx = nz, fz = -nx;
            for (int k = 0; k < 5; k++) {
                int v0 = b_v(x + nx * o[k][0], o[k][1], zc + nz * o[k][0]);
                int v1 = b_v(x + nx * o[k + 1][0], o[k + 1][1], zc + nz * o[k + 1][0]);
                int v2 = b_v(x + fx * 0.8f + nx * o[k + 1][0], o[k + 1][1], zc + fz * 0.8f + nz * o[k + 1][0]);
                int v3 = b_v(x + fx * 0.8f + nx * o[k][0], o[k][1], zc + fz * 0.8f + nz * o[k][0]);
                b_quad_out(v0, v1, v2, v3, shade_rgb(t->tun_glow, 0.75f), -fx, 0, -fz);
            }
        }
    }
}

/* the tube's deck: dark plates with lane lights */
static void b_deck(int c)
{
    const track_def_t *t = g_trk;
    int ns = SEG + 1, j0 = c * SEG, base = B_NV();
    static const float d[5] = { -1.f, -0.36f, 0.f, 0.36f, 1.f };
    for (int i = 0; i < ns; i++) {
        float x = (float)(j0 + i) * STA, zc, nx, nz, w, lean, top;
        trk_canyon(x, &zc, NULL, &nx, &nz);
        bell_at(x, c, &w, &lean, &top);
        if (g_tr.chunk_kind[c] == CK_MOUTH)
            w += 5.f * (1.f - (float)i / (float)SEG);   /* under the canyon walls' feet at the start */
        for (int k = 0; k < 5; k++)
            b_v(x + nx * d[k] * (w + 1.f), 0, zc + nz * d[k] * (w + 1.f));
    }
    for (int i = 0; i + 1 < ns; i++)
        for (int k = 0; k < 4; k++) {
            int a = base + i * 5 + k, b = a + 5;
            bool lane = (k == 1 || k == 2) && ((j0 + i) % 4 == 0);
            uint32_t col = lane ? shade_rgb(t->tun_glow, 0.7f) : shade_rgb(t->tun_floor, ((j0 + i) & 1) ? 0.9f : 1.05f);
            b_quad_out(a, b, b + 1, a + 1, col, 0, 1, 0);
        }
}

typedef struct {
    e3d_mesh *wall[2], *floor[2], *glow;
    float cx;
} chunk_t;
static chunk_t g_ch[NCH];
static e3d_mesh *m_ring, *m_door, *m_beam, *m_emit, *m_vent, *m_puff;

bool trk_build(int track)
{
    if (track < 0 || track >= k_ntracks)
        track = 0;
    g_trk = &k_tracks[track];
    place_features();
    for (int c = 0; c < NCH; c++) {
        chunk_t *ch = &g_ch[c];
        ch->cx = ((float)c + 0.5f) * CH_LEN;
        int kind = g_tr.chunk_kind[c];
        for (int lod = 0; lod < 2; lod++) {
            b_reset();
            if (kind == CK_TUBE)
                b_tube(c, false);
            else {
                b_walls(c, lod);
                if (kind == CK_MOUTH)
                    b_tube(c, false);
            }
            ch->wall[lod] = b_bake(kind == CK_OPEN ? 65.f : 62.f);
            b_reset();
            if (kind != CK_OPEN)
                b_deck(c);
            else
                b_floor(c, lod);
            ch->floor[lod] = b_bake(1.f);
            if (!ch->wall[lod] || !ch->floor[lod])
                return false;
        }
        ch->glow = NULL;
        if (kind != CK_OPEN) {
            b_reset();
            b_tube(c, true);
            ch->glow = b_bake(1.f);
        }
    }
    b_reset();
    b_ring(5.5f, 0.45f, 16, 0xFFFFFF, 0xD0D0D0);
    m_ring = b_bake(60.f);
    b_reset();
    b_box(-0.6f, 0, 0, 0.6f, TUN_H, TUN_HW, 0x707888);
    b_box(-0.7f, TUN_H * 0.45f, 0.2f, 0.7f, TUN_H * 0.55f, TUN_HW, 0xE0B020);
    m_door = b_bake(30.f);
    b_reset();
    b_box(-0.12f, -0.12f, -0.5f, 0.12f, 0.12f, 0.5f, 0xFFFFFF);
    m_beam = b_bake(1.f);
    b_reset();
    b_box(-1.2f, -1.2f, -1.f, 1.2f, 1.2f, 1.f, 0x383C44);
    b_box(-0.5f, -0.5f, -1.3f, 0.5f, 0.5f, 1.3f, 0xC02010);
    m_emit = b_bake(30.f);
    b_reset();
    {
        /* a vent: an octagonal grate on the floor */
        int base = B_NV();
        int cv = b_v(0, 0.08f, 0);
        for (int i = 0; i < 8; i++) {
            float a = PI2 * (float)i / 8.f;
            b_v(cosf(a) * 6.f, 0.08f, sinf(a) * 6.f);
        }
        float ctr[3] = { 0, -5.f, 0 };
        for (int i = 0; i < 8; i++)
            b_tri(cv, base + 1 + i, base + 1 + (i + 1) % 8, (i & 1) ? 0x202428 : 0x343A40, ctr);
    }
    m_vent = b_bake(1.f);
    b_reset();
    {
        /* a puff of the updraft: a flat ring lying in the xz plane */
        int base = B_NV();
        for (int i = 0; i < 10; i++) {
            float a = PI2 * (float)i / 10.f;
            b_v(cosf(a) * 4.6f, 0, sinf(a) * 4.6f);
            b_v(cosf(a) * 5.4f, 0, sinf(a) * 5.4f);
        }
        float ctr[3] = { 0, -3.f, 0 };
        for (int i = 0; i < 10; i++) {
            int j = (i + 1) % 10;
            b_quad(base + 2 * i, base + 2 * i + 1, base + 2 * j + 1, base + 2 * j, 0xFFFFFF, ctr);
        }
    }
    m_puff = b_bake(1.f);
    return m_ring && m_door && m_beam && m_emit && m_vent && m_puff;
}

void trk_free(void)
{
    for (int c = 0; c < NCH; c++) {
        for (int l = 0; l < 2; l++) {
            e3d_mesh_free(g_ch[c].wall[l]);
            e3d_mesh_free(g_ch[c].floor[l]);
            g_ch[c].wall[l] = g_ch[c].floor[l] = NULL;
        }
        e3d_mesh_free(g_ch[c].glow);
        g_ch[c].glow = NULL;
    }
    e3d_mesh *all[] = { m_ring, m_door, m_beam, m_emit, m_vent, m_puff };
    for (size_t i = 0; i < sizeof(all) / sizeof(all[0]); i++)
        e3d_mesh_free(all[i]);
    m_ring = m_door = m_beam = m_emit = m_vent = m_puff = NULL;
}

/* ── Drawing ─────────────────────────────────────────────────────────────── */
#define NEAR_D (g_view_d * (96.f / 440.f))   /* the LOD switch: 96 m at the full view distance */
static const uint32_t k_rainbow[6] = { 0xFF3030, 0xFF9A20, 0xFFE830, 0x30F060, 0x30B0FF, 0xB050FF };

/* is something at (x, z) in front of the camera and in range? (x relative-wrapped) */
static bool in_view(float dx, float dz, float fx, float fz, float back, float range)
{
    float ahead = dx * fx + dz * fz;
    return ahead > -back && ahead < range;
}

void trk_draw(e3d_t *e, float cx, float cz, float cam_h, float t, bool walls)
{
    float fx = cosf(cam_h), fz = sinf(cam_h);
    int vis[NCH], nvis = 0;
    float off[NCH], dist[NCH];
    for (int c = 0; c < NCH; c++) {
        float dx = wrapx(g_ch[c].cx - cx);
        if (dx < -48.f || dx > g_view_d)
            continue;
        /* chunks whose middle is well behind the camera's view direction */
        float zc;
        trk_canyon(g_ch[c].cx, &zc, NULL, NULL, NULL);
        if ((dx * fx + (zc - cz) * fz) < -60.f)
            continue;
        vis[nvis] = c;
        off[nvis] = cx + dx - g_ch[c].cx;
        dist[nvis] = fabsf(dx);
        nvis++;
    }
    e3d_mat m;
    if (!walls) {
        for (int i = 0; i < nvis; i++) {
            e3d_move(&m, off[i], 0, 0);
            draw_obj(e, g_ch[vis[i]].floor[dist[i] > NEAR_D + 30.f], &m, -1, E3D_FLOOR);
        }
        return;
    }
    for (int i = 0; i < nvis; i++) {
        e3d_move(&m, off[i], 0, 0);
        draw_obj(e, g_ch[vis[i]].wall[dist[i] > NEAR_D], &m, -1, E3D_NO_SHADOW);
        if (g_ch[vis[i]].glow)
            draw_obj(e, g_ch[vis[i]].glow, &m, -1, E3D_NO_SHADOW | E3D_UNLIT | E3D_FLAT);
    }

    /* boost hoops: colours chase through the set */
    for (int i = 0; i < g_tr.nring; i++) {
        const ring_t *r = &g_tr.ring[i];
        float dx = wrapx(r->x - cx);
        if (!in_view(dx, r->z - cz, fx, fz, 6.f, g_view_d * 0.8f))
            continue;
        int ci = ((int)(t * 8.f) + i) % 6;
        if (ci < 0)
            ci += 6;
        m = mat_orient(cx + dx, r->y, r->z, trk_dir(r->x), 0, 0, 1.f);
        draw_obj(e, m_ring, &m, (int32_t)k_rainbow[ci], E3D_UNLIT | E3D_NO_SHADOW);
    }
    /* laser gates: emitters on both walls, beams when on */
    for (int i = 0; i < g_tr.nlaser; i++) {
        const laser_t *l = &g_tr.laser[i];
        float dx = wrapx(l->x - cx);
        if (!in_view(dx, l->z - cz, fx, fz, 6.f, g_view_d * 0.8f))
            continue;
        float zc, hw, nx, nz;
        trk_canyon(l->x, &zc, &hw, &nx, &nz);
        float h = trk_dir(l->x);
        for (int k = 0; k < LASER_YS; k++) {
            float y = k_laser_y[k], half = hw + y * LEAN;
            for (int s = -1; s <= 1; s += 2) {
                m = mat_orient(cx + dx + nx * half * (float)s, y, zc + nz * half * (float)s, h, 0, 0, 1.f);
                draw_obj(e, m_emit, &m, -1, E3D_NO_SHADOW);
            }
            if (trk_laser_on(l, k, t)) {
                e3d_mat r;
                m = mat_orient(cx + dx, y, zc, h, 0, 0, 1.f);
                e3d_scale(&r, 1.f + 0.6f * sinf(t * 40.f + (float)k), 1.f + 0.6f * sinf(t * 40.f + (float)k), 2.f * half);
                e3d_mul(&m, &r);
                draw_obj(e, m_beam, &m, ((int)(t * 20.f) & 1) ? 0xFF2010 : 0xFF8060, E3D_UNLIT | E3D_NO_SHADOW | E3D_FLAT);
            }
        }
    }
    /* blast doors */
    for (int i = 0; i < g_tr.ndoor; i++) {
        const door_t *d = &g_tr.door[i];
        float dx = wrapx(d->x - cx);
        if (!in_view(dx, d->z - cz, fx, fz, 6.f, g_view_d * 0.6f))
            continue;
        float zc, nx, nz;
        trk_canyon(d->x, &zc, NULL, &nx, &nz);
        float gap = trk_door_gap(d, t), h = trk_dir(d->x);
        for (int s = -1; s <= 1; s += 2) {
            m = mat_orient(cx + dx + nx * gap * (float)s, 0, zc + nz * gap * (float)s, h, 0, 0, 1.f);
            if (s < 0) {
                e3d_mat r;
                e3d_scale(&r, 1.f, 1.f, -1.f);
                e3d_mul(&m, &r);
            }
            draw_obj(e, m_door, &m, -1, E3D_NO_SHADOW | (s < 0 ? E3D_DOUBLE_SIDED : 0));
        }
    }
    /* updraft vents: a grate and rising rings */
    for (int i = 0; i < g_tr.nvent; i++) {
        const vent_t *v = &g_tr.vent[i];
        float dx = wrapx(v->x - cx);
        if (!in_view(dx, v->z - cz, fx, fz, 10.f, g_view_d * 0.7f))
            continue;
        m = mat_orient(cx + dx, 0, v->z, 0, 0, 0, 1.f);
        draw_obj(e, m_vent, &m, -1, E3D_NO_SHADOW | E3D_FLAT);
        for (int k = 0; k < 4; k++) {
            float u = fmodf(t * 0.6f + (float)k * 0.25f, 1.f);
            m = mat_orient(cx + dx, 2.f + u * 36.f, v->z, u * 3.f, 0, 0, 0.7f + 0.6f * u);
            draw_obj(e, m_puff, &m, (int32_t)mix_rgb(0xE8FFFF, 0x80A0B0, u), E3D_UNLIT | E3D_NO_SHADOW | E3D_DOUBLE_SIDED | E3D_FLAT);
        }
    }
}
