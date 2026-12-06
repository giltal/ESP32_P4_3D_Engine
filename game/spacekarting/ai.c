/*
 * Space Karting: the computer drivers.
 *
 * A driver is anything that fills a kart_input_t each step; this one reads the world. It follows a
 * racing line worked out once per track (the canyon's centre line pulled straight between the
 * walls), then bends it for what is ahead: hoops (boost), pods (when it has room for a bonus), the
 * gaps between laser beams, arches, tunnel mouths, blast doors (it brakes if the gap will be shut
 * when it gets there), mines and karts in the way. It uses bonuses by simple rules. No random
 * numbers: what it does follows from the world, so it can run inside the deterministic step.
 *
 * Levels (kart_t.ai_lvl): 0 easy, 1 normal, 2 hard: top speed, how close it keeps to the line,
 * how well it uses hoops and bonuses. A light rubber band keeps the field together.
 */
#include "sk.h"

static float s_line[NSTA];      /* lateral of the racing line at each 4 m station */

void ai_build_line(void)
{
    static float cx[NSTA], cz[NSTA], nx[NSTA], nz[NSTA], lim[NSTA];
    for (int j = 0; j < NSTA; j++) {
        float x = (float)j * STA, hw;
        trk_canyon(x, &cz[j], &hw, &nx[j], &nz[j]);
        cx[j] = x;
        env_t e;
        trk_env(x, &e);
        float l = env_lat(&e, 10.f) - 5.f;
        if (e.kind != 0)
            l = TUN_HW - 5.f;
        /* look a little ahead too: the line must already be inside before a tunnel mouth */
        trk_env(x + 40.f, &e);
        if (e.kind != 0)
            l = fminf(l, TUN_HW - 5.f);
        lim[j] = fmaxf(l, 2.f);
        s_line[j] = 0;
    }
    const int K = 7;
    for (int it = 0; it < 160; it++)
        for (int j = 0; j < NSTA; j++) {
            int a = (j - K + NSTA) % NSTA, b = (j + K) % NSTA;
            float ax = cx[a] + nx[a] * s_line[a], az = cz[a] + nz[a] * s_line[a];
            float bx = cx[b] + nx[b] * s_line[b], bz = cz[b] + nz[b] * s_line[b];
            if (b < j)
                bx += LOOP_L;
            if (a > j)
                ax -= LOOP_L;
            float mx = (ax + bx) * 0.5f - cx[j], mz = (az + bz) * 0.5f - cz[j];
            float l = mx * nx[j] + mz * nz[j];
            s_line[j] += (clampf(l, -lim[j], lim[j]) - s_line[j]) * 0.7f;
        }
}

/* the drivers' memory lives in the world: a snapshot carries it (net.h) */
#define s_ai g_w.ai

void ai_reset(void) { memset(g_w.ai, 0, sizeof(g_w.ai)); }

static float line_at(float x)
{
    float f = wrap_pos(x) / STA;
    int j = (int)f;
    float u = f - (float)j;
    return s_line[j % NSTA] * (1.f - u) + s_line[(j + 1) % NSTA] * u;
}

/* how far ahead (along x) something at fx is, wrapped */
static float ahead_of(float fx, float x) { return wrapx(fx - x); }

static bool want_item(int i, int t, float *dist_ahead_kart)
{
    const kart_t *k = &g_w.k[i];
    int lvl = k->ai_lvl;
    float ahead = 1e9f, behind = 1e9f;
    bool in_front = false;
    for (int j = 0; j < g_w.nk; j++) {
        if (j == i)
            continue;
        float d = g_w.k[j].prog - k->prog;
        if (d > 0 && d < ahead) {
            ahead = d;
            float dz = g_w.k[j].z - k->z, dx = wrapx(g_w.k[j].x - k->x);
            in_front = fabsf(wrapf(atan2f(dz, dx) - k->h)) < 0.25f;
        }
        if (d < 0 && -d < behind)
            behind = -d;
    }
    *dist_ahead_kart = ahead;
    float held = g_w.race_t - s_ai[i].held_t;
    switch (t) {
    case IT_SEEKER: return ahead < 260.f;
    case IT_FLARES: return ahead < 70.f && in_front;
    case IT_MINE:
    case IT_WELL:   return behind < 45.f || held > 9.f;
    case IT_SHIELD: {
        for (int n = 0; n < MAX_OBJ; n++) {
            const obj_t *o = &g_w.obj[n];
            if (o->on && o->type == OB_SEEKER && o->target == i) {
                float dx = wrapx(o->p[0] - k->x), dz = o->p[2] - k->z;
                if (dx * dx + dz * dz < 60.f * 60.f)
                    return true;
            }
        }
        return held > (lvl >= 2 ? 20.f : 8.f);
    }
    case IT_BOOST: {
        float c = fabsf(wrapf(trk_dir(k->x + 150.f) - trk_dir(k->x)));
        return c < 0.25f || k->place > 2;
    }
    case IT_MAGNET: return ahead < 120.f;
    case IT_PHASE:
        for (int n = 0; n < g_tr.nlaser; n++) {
            float d = ahead_of(g_tr.laser[n].x, k->x);
            if (d > 10.f && d < 50.f)
                return true;
        }
        return held > 12.f;
    }
    return false;
}

void ai_think(int i, kart_input_t *out)
{
    const kart_t *k = &g_w.k[i];
    ai_t *a = &s_ai[i];
    int lvl = k->ai_lvl;
    memset(out, 0, sizeof(*out));
    out->btn = KI_GAS;
    if (g_w.state != RS_RACE && !k->done)
        return;

    float la = 34.f + k->v * 0.55f;
    float ax = k->x + la;
    float tl = line_at(ax), ty = 10.f + 3.f * sinf((float)i * 1.7f + g_w.race_t * 0.13f);
    /* each driver a little off the line, wandering slowly; easy ones more */
    tl += (2.f + 2.f * (float)(2 - lvl)) * sinf(g_w.race_t * 0.21f + (float)i * 2.3f);
    bool aimed = false;

    /* hoops ahead */
    float best = 95.f;
    for (int n = 0; n < g_tr.nring; n++) {
        const ring_t *r = &g_tr.ring[n];
        float d = ahead_of(r->x, k->x);
        if (d > 2.f && d < best && (lvl >= 1 || ((n + i) % 3) != 0)) {
            best = d;
            tl = r->lat;
            ty = r->y;
            ax = r->x;
            aimed = true;
        }
    }
    /* pods, while there is room for a bonus */
    if (!aimed && k->nheld < MAX_HELD) {
        float bd = 1e9f;
        for (int p = 0; p < g_tr.npod; p++) {
            if (g_w.pod_t[p] > 0)
                continue;
            const pod_t *pd = &g_tr.pod[p];
            float d = ahead_of(pd->x, k->x);
            if (d < 12.f || d > 130.f)
                continue;
            float klat = trk_lat(k->x, k->z, NULL);
            float cost = fabsf(pd->lat - klat) + fabsf(pd->y - k->y) * 1.5f + (float)((p + i) % 4) * 3.f;
            if (cost < bd) {
                bd = cost;
                tl = pd->lat;
                ty = pd->y;
                ax = pd->x;
                aimed = true;
            }
        }
    }
    /* laser gates: the gap between beams nearest to where it is going */
    for (int n = 0; n < g_tr.nlaser; n++) {
        float d = ahead_of(g_tr.laser[n].x, k->x);
        if (d > 0 && d < 110.f) {
            static const float gaps[4] = { 2.6f, 12.f, 24.5f, 38.f };
            float g = gaps[1], gd = 1e9f;
            for (int q = 0; q < 4; q++)
                if (fabsf(gaps[q] - ty) < gd) {
                    gd = fabsf(gaps[q] - ty);
                    g = gaps[q];
                }
            ty = g;
        }
    }
    /* arches: under them */
    for (int n = 0; n < g_tr.narch; n++) {
        float d = ahead_of(g_tr.arch[n].x, k->x);
        if (d > -4.f && d < 90.f)
            ty = fminf(ty, 15.f);
    }
    /* tunnels: inside the tube in good time */
    env_t e;
    trk_env(k->x + 45.f, &e);
    if (e.kind != 0 || trk_in_tunnel(k->x)) {
        ty = clampf(ty, 4.f, TUN_H - 6.f);
        tl = clampf(tl, -(TUN_HW - 4.f), TUN_HW - 4.f);
    }
    /* blast doors: the middle, and brake if the gap will be shut */
    for (int n = 0; n < g_tr.ndoor; n++) {
        const door_t *d = &g_tr.door[n];
        float dd = ahead_of(d->x, k->x);
        if (dd > 0 && dd < 120.f) {
            tl = 0;
            if (lvl >= 1 && k->v > 1.f) {
                float gap = trk_door_gap(d, g_w.race_t + dd / k->v);
                if (gap < 3.2f && dd < 70.f)
                    out->btn = KI_BRAKE;
            }
        }
    }
    /* mines and wells near its path: round them */
    for (int n = 0; n < MAX_OBJ; n++) {
        const obj_t *o = &g_w.obj[n];
        if (!o->on || (o->type != OB_MINE && o->type != OB_WELL))
            continue;
        float d = ahead_of(o->p[0], k->x);
        if (d < 5.f || d > 80.f)
            continue;
        float ol = trk_lat(o->p[0], o->p[2], NULL), rad = o->type == OB_WELL ? 17.f : 6.f;
        if (fabsf(ol - tl) < rad && fabsf(o->p[1] - ty) < rad)
            tl = ol + (ol > 0 ? -rad : rad);
    }
    /* a kart right ahead: pass it on the other side */
    for (int j = 0; j < g_w.nk; j++) {
        if (j == i)
            continue;
        const kart_t *q = &g_w.k[j];
        float d = wrapx(q->x - k->x);
        if (d > 0 && d < 28.f && q->v < k->v + 3.f) {
            float ql = trk_lat(q->x, q->z, NULL);
            if (fabsf(ql - tl) < 4.5f && fabsf(q->y - ty) < 4.f)
                tl = ql + (ql > 0 ? -6.f : 6.f);
        }
    }
    trk_env(ax, &e);
    float lim = env_lat(&e, ty) - 2.f;
    tl = clampf(tl, -lim, lim);
    ty = clampf(ty, e.ymin + 0.8f, e.ymax - 1.f);

    /* steer for the point; climb for the height (as Gorgewing's autopilot) */
    float az = trk_z(ax, tl), dx = wrapx(ax - k->x);
    float want = atan2f(az - k->z, dx);
    float sx = clampf(wrapf(want - k->h) * 2.8f - k->yr * 0.35f, -1.f, 1.f);
    float sy = clampf((ty - k->y) * 0.10f - k->p * 1.4f, -1.f, 1.f);
    out->steer = (int8_t)(sx * 127.f);
    out->climb = (int8_t)(sy * 127.f);

    /* the rubber band: a little faster when far behind the leader, slower when far ahead */
    {
        float lead = -1e9f, last = 1e9f;
        for (int j = 0; j < g_w.nk; j++) {
            lead = fmaxf(lead, g_w.k[j].prog);
            last = fminf(last, g_w.k[j].prog);
        }
        float h = -1;
        for (int j = 0; j < g_w.nk; j++)
            if (g_w.k[j].human)
                h = g_w.k[j].prog;
        float trim = 0;
        if (h > -1e8f) {
            float gap = k->prog - h;
            trim = clampf(-gap / 4000.f, -0.06f, 0.05f);
        }
        ((kart_t *)k)->trim = trim;
    }

    /* bonuses: pick the first worth using; one at a time */
    if (k->nheld > 0 && g_w.race_t - a->last_use > (lvl >= 2 ? 0.6f : 1.5f)) {
        if (a->held_t <= 0)
            a->held_t = g_w.race_t;
        for (int s = 0; s < k->nheld; s++) {
            float da;
            if (!want_item(i, k->held[s], &da))
                continue;
            if (s != k->sel)
                out->btn |= KI_NEXT;
            else {
                out->btn |= KI_USE;
                a->last_use = g_w.race_t;
                a->held_t = 0;
            }
            break;
        }
    }
}
