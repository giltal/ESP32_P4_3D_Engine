/*
 * Space Karting: the karts. They fly: the stick steers and climbs (as Gorgewing's jet), A is the
 * gas, X the air brake. The canyon walls, the tunnel tubes, arches and blast doors keep them in;
 * laser beams and bonuses spin them; vents lift them; hoops boost them.
 */
#include "sk.h"

const driver_def_t k_drivers[MAX_KARTS] = {
    { "VEXA", "SKYFOX", 0xE8701C, 0x5A2A10, 0xF4F4F4, 0x2A2E38, 0xF0F0F0, 1.00f, 1.00f, 1.05f },
    { "BOLT-7", "TINCAN", 0x3C78D8, 0x1E3A68, 0xF0D020, 0x707880, 0xA8B0B8, 0.95f, 1.03f, 0.96f },
    { "GRAX", "SCALEBACK", 0x48A838, 0x24541C, 0xA050D0, 0x3A6A30, 0x2A4A24, 1.06f, 0.98f, 1.00f },
    { "MIRA SOL", "SUNDART", 0xD02C88, 0x601440, 0xF0B020, 0xF0E0C0, 0x202020, 1.00f, 1.00f, 1.02f },
};

/* the grid: two rows of two behind the line */
void kart_place(kart_t *k, int slot)
{
    float x = wrap_pos(-14.f - 12.f * (float)(slot / 2));
    float lat = (slot & 1) ? 6.f : -6.f;
    memset(k, 0, sizeof(*k));
    k->x = x;
    k->z = trk_z(x, lat);
    k->y = 6.f;
    k->h = trk_dir(x);
    k->v = 0;
    k->prog = -14.f - 12.f * (float)(slot / 2);
    k->lap = -1;
    k->px = k->x;
    k->py = k->y;
    k->pz = k->z;
    k->ph = k->h;
    k->best_lap = 0;
    k->place = slot + 1;
}

/* crossed the plane at fx between the last step and now (positions wrapped) */
static bool crossed(float fx, float x0, float x1)
{
    float d0 = wrapx(fx - x0), d1 = wrapx(fx - x1);
    return d0 > 0 && d1 <= 0 && d0 < 30.f;
}

void kart_hit(kart_t *k, int idx, int by, float spin)
{
    if (k->phase_t > 0 || k->spin_t > 0.2f)
        return;
    if (k->shield_t > 0) {
        k->shield_t = 0;
        ev_push(EV_BLOCK, idx, by, 0);
        return;
    }
    k->spin_t = spin;
    k->v *= 0.5f;
    k->boost_t = 0;
    k->hit_t = 1.f;
    ev_push(EV_HIT, idx, by, 0);
}

void kart_stall(kart_t *k, int idx, float secs)
{
    if (k->phase_t > 0)
        return;
    if (k->shield_t > 0) {
        k->shield_t = 0;
        ev_push(EV_BLOCK, idx, 255, 0);
        return;
    }
    k->stall_t = secs;
    k->boost_t = 0;
    k->hit_t = 1.f;
    ev_push(EV_STALL, idx, 0, 0);
}

void kart_step(kart_t *k, int idx, const kart_input_t *in, float dt)
{
    const driver_def_t *d = &k_drivers[k->kind];
    k->px = k->x;
    k->py = k->y;
    k->pz = k->z;
    k->ph = k->h;
    k->pp = k->p;
    k->proll = k->roll;

    bool racing = g_w.state == RS_RACE && !k->done;
    float s = (float)in->steer / 127.f, c = (float)in->climb / 127.f;
    float gas = (in->btn & KI_GAS) ? 1.f : (float)in->thr / 255.f;
    bool brake = (in->btn & KI_BRAKE) != 0;
    if (!racing && !k->done) {        /* on the grid: hold position, rev the engine */
        gas = 0;
        s = c = 0;
    }
    if (k->stall_t > 0) {
        k->stall_t -= dt;
        gas = 0;
        c = -0.35f;
    }
    if (k->spin_t > 0) {
        k->spin_t -= dt;
        s *= 0.2f;
        gas *= 0.3f;
    }
    if (k->boost_t > 0)
        k->boost_t -= dt;
    if (k->chain_t > 0)
        k->chain_t -= dt;
    else
        k->rings = 0;
    if (k->shield_t > 0)
        k->shield_t -= dt;
    if (k->phase_t > 0)
        k->phase_t -= dt;
    if (k->wall_t > 0)
        k->wall_t -= dt;
    if (k->hit_t > 0)
        k->hit_t -= dt;
    if (k->ring_t > 0)
        k->ring_t -= dt;

    /* speed: the gas sets a target; boosts above it, the brake well below */
    float top = V_TOP * d->top * (k->human ? 1.f : (0.92f + 0.03f * (float)k->ai_lvl) * (1.f + k->trim));
    float vt = V_COAST + (top - V_COAST) * gas;
    float rate = 0.55f + 0.5f * d->accel * gas;
    if (k->magnet_t > 0) {
        k->magnet_t -= dt;
        vt *= 1.12f;
    }
    if (!racing && !k->done)
        vt = 0;
    if (k->boost_t > 0) {
        vt = V_MAX * k->boost_lv * d->top;
        rate = 3.f;
    } else if (brake) {
        vt = 14.f;
        rate = 1.6f;
    } else if (k->v > vt)
        rate = 0.5f;
    if (k->spin_t > 0)
        vt = fminf(vt, 22.f);
    k->v += (vt - k->v) * fminf(1.f, rate * dt);

    /* turning: the yaw rate follows the stick; a little less at full speed */
    float turn = YAW_MAX * d->turn * (1.1f - 0.25f * clampf(k->v / V_BOOST, 0, 1));
    k->yr += (s * turn - k->yr) * fminf(1.f, 6.f * dt);
    k->h = wrapf(k->h + k->yr * dt);
    float hc = trk_dir(k->x), dh = wrapf(k->h - hc);
    if (dh > 1.2f) {
        k->h = wrapf(hc + 1.2f);
        k->yr = fminf(k->yr, 0);
    } else if (dh < -1.2f) {
        k->h = wrapf(hc - 1.2f);
        k->yr = fmaxf(k->yr, 0);
    }
    float roll_t = -(k->yr / YAW_MAX) * 55.f * RAD;
    if (k->spin_t > 0)
        roll_t = k->spin_t * 18.f;
    k->roll += (roll_t - k->roll) * fminf(1.f, (k->spin_t > 0 ? 30.f : 6.f) * dt);
    k->p += (c * PITCH_MAX - k->p) * fminf(1.f, 3.5f * dt);

    /* move */
    float x0 = k->x;
    float cp = cosf(k->p);
    k->x += (k->v * cp * cosf(k->h) + k->kv[0]) * dt;
    k->z += (k->v * cp * sinf(k->h) + k->kv[2]) * dt;
    k->y += (k->v * sinf(k->p) + k->kv[1]) * dt;
    float kd = expf(-2.6f * dt);
    for (int i = 0; i < 3; i++)
        k->kv[i] *= kd;
    k->x = wrap_pos(k->x);

    /* updraft vents */
    for (int i = 0; i < g_tr.nvent; i++) {
        const vent_t *v = &g_tr.vent[i];
        float dx = wrapx(v->x - k->x), dz = v->z - k->z;
        if (dx * dx + dz * dz < 36.f && k->y < 40.f)
            k->kv[1] = fminf(k->kv[1] + 40.f * dt, 16.f);
    }

    /* the canyon or the tube */
    env_t env;
    trk_env(k->x, &env);
    if (k->y < env.ymin) {
        k->y = env.ymin;
        if (k->p < 0)
            k->p *= 0.5f;
        if (k->kv[1] < 0)
            k->kv[1] = 0;
    }
    if (k->y > env.ymax) {
        k->y = env.ymax;
        if (k->p > 0)
            k->p *= 0.5f;
        if (k->kv[1] > 0)
            k->kv[1] = 0;
        if (env.kind != 0 && k->wall_t <= 0) {
            k->wall_t = 0.25f;
            ev_push(EV_WALL, idx, 0, 0);
        }
    }
    float hw, lat = trk_lat(k->x, k->z, &hw), lim = env_lat(&env, k->y);
    if (fabsf(lat) > lim) {
        float sg = lat > 0 ? 1.f : -1.f;
        k->z = trk_z(k->x, sg * lim);
        /* turn it along the wall, lose speed */
        float dh2 = wrapf(k->h - hc);
        if (dh2 * sg > 0) {
            k->h = wrapf(hc + dh2 * 0.4f);
            k->yr *= 0.3f;
        }
        k->v -= (k->phase_t > 0 ? 4.f : 22.f) * dt;
        if (k->kv[2] * sg > 0)
            k->kv[2] = 0;
        if (k->wall_t <= 0)
            ev_push(EV_WALL, idx, 0, 0);
        k->wall_t = 0.25f;
    }

    /* arches: under or over */
    for (int i = 0; i < g_tr.narch; i++) {
        const arch_t *a = &g_tr.arch[i];
        float dx = wrapx(a->x - k->x);
        if (fabsf(dx) > 3.5f + KART_HALF)
            continue;
        float u = trk_lat(a->x, k->z, NULL) / ARCH_SPAN(a->hw), yb = arch_yb(u) - 1.4f;
        float yt = 40.f + 4.f * (1.f - u * u) + 1.4f;
        if (fabsf(u) < 1.2f && k->y > yb && k->y < yt) {
            k->y = k->y > (yb + yt) * 0.5f && yt < CEIL ? yt : yb;
            k->v -= 30.f * dt;
            k->p *= 0.3f;
            if (k->wall_t <= 0)
                ev_push(EV_WALL, idx, 0, 0);
            k->wall_t = 0.25f;
        }
    }

    /* blast doors */
    for (int i = 0; i < g_tr.ndoor; i++) {
        const door_t *dr = &g_tr.door[i];
        if (!crossed(dr->x, x0, k->x) || k->phase_t > 0)
            continue;
        float gap = trk_door_gap(dr, g_w.race_t) - KART_HALF, l2 = trk_lat(dr->x, k->z, NULL);
        if (fabsf(l2) > gap) {
            /* bounced back off the door, and nudged toward the gap */
            k->x = wrap_pos(dr->x - 1.2f);
            k->v *= 0.45f;
            k->kv[0] = -6.f;
            k->kv[2] = 0;
            float nx, nz;
            trk_canyon(dr->x, NULL, NULL, &nx, &nz);
            float in = l2 > 0 ? -9.f : 9.f;
            k->kv[0] += nx * in;
            k->kv[2] += nz * in;
            ev_push(EV_DOOR, idx, 0, 0);
        }
    }

    /* laser beams */
    for (int i = 0; i < g_tr.nlaser; i++) {
        const laser_t *l = &g_tr.laser[i];
        if (!crossed(l->x, x0, k->x))
            continue;
        for (int b = 0; b < LASER_YS; b++)
            if (trk_laser_on(l, b, g_w.race_t) && fabsf(k->y - k_laser_y[b]) < 1.5f) {
                if (k->phase_t <= 0) {
                    ev_push(EV_LASER, idx, 0, 0);
                    kart_hit(k, idx, 255, 0.8f);
                }
                break;
            }
    }

    /* boost hoops */
    for (int i = 0; i < g_tr.nring; i++) {
        const ring_t *r = &g_tr.ring[i];
        if (!crossed(r->x, x0, k->x))
            continue;
        float dl = trk_lat(r->x, k->z, NULL) - r->lat, dy = k->y - r->y;
        if (dl * dl + dy * dy < (r->r - 0.6f) * (r->r - 0.6f)) {
            k->rings = k->chain_t > 0 ? k->rings + 1 : 1;
            k->chain_t = RING_CHAIN_S;
            float lv = fminf(RING_LV0 + RING_LV_STEP * (float)(k->rings - 1), RING_LV_MAX);
            if (k->boost_t <= 0 || lv > k->boost_lv)
                k->boost_lv = lv;
            k->boost_t = fmaxf(k->boost_t, 0.9f);
            k->ring_t = 0.4f;
            ev_push(EV_RING, idx, 0, 0);
        }
    }
    if (k->v < 0)
        k->v = 0;
}

/* karts bump into each other: pushed apart, the one behind gives speed to the one ahead */
void kart_collide_all(void)
{
    for (int i = 0; i < g_w.nk; i++)
        for (int j = i + 1; j < g_w.nk; j++) {
            kart_t *a = &g_w.k[i], *b = &g_w.k[j];
            if (a->phase_t > 0 || b->phase_t > 0)
                continue;
            float d[3] = { wrapx(b->x - a->x), b->y - a->y, b->z - a->z };
            float dd = d[0] * d[0] + d[1] * d[1] + d[2] * d[2], r = 2.f * KART_R;
            if (dd >= r * r || dd < 1e-4f)
                continue;
            float n = sqrtf(dd), push = (r - n) * 0.5f;
            for (int k = 0; k < 3; k++)
                d[k] /= n;
            a->x = wrap_pos(a->x - d[0] * push);
            a->y -= d[1] * push;
            a->z -= d[2] * push;
            b->x = wrap_pos(b->x + d[0] * push);
            b->y += d[1] * push;
            b->z += d[2] * push;
            float imp = 7.f;
            for (int k = 0; k < 3; k++) {
                a->kv[k] -= d[k] * imp;
                b->kv[k] += d[k] * imp;
            }
            /* a shield bumps harder */
            if (a->shield_t > 0)
                b->v *= 0.85f;
            if (b->shield_t > 0)
                a->v *= 0.85f;
            float avg = (a->v + b->v) * 0.5f;
            a->v = avg + (a->v - avg) * 0.6f;
            b->v = avg + (b->v - avg) * 0.6f;
            if (a->wall_t <= 0 || b->wall_t <= 0)
                ev_push(EV_BUMP, i, j, 0);
            a->wall_t = b->wall_t = 0.2f;
        }
}

/* ── Models: nose along +x, y up, z to the right ─────────────────────────── */
static e3d_mesh *m_kart[MAX_KARTS][2], *m_flame, *m_shield;

static e3d_mesh *make_kart(const driver_def_t *d, bool far)
{
    b_reset();
    if (far) {
        b_box(-1.7f, -0.25f, -0.8f, 1.5f, 0.35f, 0.8f, d->body);
        b_box(-1.4f, -0.3f, -1.25f, 1.1f, 0.05f, -0.8f, d->dark);
        b_box(-1.4f, -0.3f, 0.8f, 1.1f, 0.05f, 1.25f, d->dark);
        b_box(-0.6f, 0.35f, -0.3f, -0.0f, 0.95f, 0.3f, d->helmet);
        return b_bake(30.f);
    }
    /* the tub: a rounded body, the nose a lower wedge */
    {
        static const float xs[6] = { 1.9f, 1.5f, 0.6f, -0.6f, -1.5f, -1.8f };
        static const float rs[6] = { 0.12f, 0.42f, 0.62f, 0.66f, 0.6f, 0.5f };
        static const float yc[6] = { -0.05f, 0.0f, 0.05f, 0.08f, 0.08f, 0.08f };
        b_round(xs, rs, yc, 6, 8, 0.6f, d->body, d->dark, d->accent, 0, d->dark);
    }
    /* four thruster pods where wheels would be */
    for (int sx = -1; sx <= 1; sx += 2)
        for (int sz = -1; sz <= 1; sz += 2) {
            float cx = sx > 0 ? 1.05f : -1.05f, cz = (float)sz * 1.02f;
            float xs[3] = { cx + 0.5f, cx, cx - 0.55f }, rs[3] = { 0.12f, 0.3f, 0.26f }, yc[3] = { -0.12f, -0.12f, -0.12f };
            e3d_mat m;
            e3d_move(&m, 0, 0, cz);
            b_tf(&m);
            b_round(xs, rs, yc, 3, 6, 1.f, d->dark, shade_rgb(d->dark, 0.7f), d->accent, 0, 0x30D0FF);
            b_tf(NULL);
            /* the strut */
            b_box(cx - 0.15f, -0.08f, sz > 0 ? 0.5f : -0.85f, cx + 0.15f, 0.04f, sz > 0 ? 0.85f : -0.5f, d->dark);
        }
    /* the engine at the back and its nozzle */
    b_box(-1.85f, 0.05f, -0.42f, -1.15f, 0.62f, 0.42f, shade_rgb(d->dark, 1.2f));
    {
        float xs[2] = { -1.85f, -2.15f }, rs[2] = { 0.32f, 0.26f }, yc[2] = { 0.33f, 0.33f };
        b_round(xs, rs, yc, 2, 6, 1.f, 0x505458, 0x404448, 0, 0, 0x181818);
    }
    /* a fin and a spoiler with the accent colour */
    {
        static const float fin[4][2] = { { -1.1f, 0.6f }, { -1.75f, 1.25f }, { -2.05f, 1.25f }, { -1.85f, 0.6f } };
        const uint32_t fc[4] = { d->accent, d->accent, d->accent, d->accent };
        b_prism(fin, 4, -0.05f, 0.05f, fc, d->accent);
        b_box(-2.05f, 1.15f, -0.7f, -1.7f, 1.25f, 0.7f, d->body);
    }
    /* the driver: shoulders and a helmet with a visor */
    b_box(-0.75f, 0.35f, -0.36f, -0.25f, 0.75f, 0.36f, d->suit);
    b_sphere(-0.48f, 1.0f, 0, 0.3f, 8, 5, d->helmet, shade_rgb(d->helmet, 0.9f));
    b_box(-0.3f, 0.92f, -0.2f, -0.17f, 1.08f, 0.2f, 0x182838);
    /* a windscreen */
    {
        static const float ws[3][2] = { { 0.25f, 0.42f }, { -0.1f, 0.78f }, { -0.15f, 0.42f } };
        const uint32_t wc[3] = { 0x8CC8E8, 0x8CC8E8, 0x8CC8E8 };
        b_prism(ws, 3, -0.42f, 0.42f, wc, 0x6CA8C8);
    }
    return b_bake(35.f);
}

bool kart_make_meshes(void)
{
    for (int i = 0; i < MAX_KARTS; i++)
        for (int l = 0; l < 2; l++)
            if (!(m_kart[i][l] = make_kart(&k_drivers[i], l != 0)))
                return false;
    b_reset();
    {
        static const float xs[3] = { 0, -1.0f, -2.4f };
        static const float rs[3] = { 0.3f, 0.22f, 0.02f };
        static const float yc[3] = { 0, 0, 0 };
        b_round(xs, rs, yc, 3, 6, 1.f, 0xFFFFFF, 0xFFFFFF, 0, 0, 0);
    }
    m_flame = b_bake(80.f);
    b_reset();
    b_sphere(0, 0, 0, 2.3f, 10, 6, 0xFFFFFF, 0xFFFFFF);
    m_shield = b_bake(1.f);
    return m_flame && m_shield;
}

void kart_free_meshes(void)
{
    for (int i = 0; i < MAX_KARTS; i++)
        for (int l = 0; l < 2; l++) {
            e3d_mesh_free(m_kart[i][l]);
            m_kart[i][l] = NULL;
        }
    e3d_mesh_free(m_flame);
    e3d_mesh_free(m_shield);
    m_flame = m_shield = NULL;
}

void kart_pose(const kart_t *k, float a, float cam_x, float o[6])
{
    float x = k->px + wrapx(k->x - k->px) * a;
    o[0] = cam_x + wrapx(x - cam_x);
    o[1] = k->py + (k->y - k->py) * a;
    o[2] = k->pz + (k->z - k->pz) * a;
    o[3] = k->ph + wrapf(k->h - k->ph) * a;
    o[4] = k->pp + (k->p - k->pp) * a;
    o[5] = k->proll + (k->roll - k->proll) * a;
}

void kart_draw(e3d_t *e, const kart_t *k, float a, float cam_x, bool near, float t)
{
    float o[6];
    kart_pose(k, a, cam_x, o);
    e3d_mat m = mat_orient(o[0], o[1], o[2], o[3], o[4], o[5], 1.f);
    bool phase = k->phase_t > 0;
    if (phase && ((int)(t * 15.f) & 1))
        draw_obj(e, m_kart[k->kind][1], &m, 0x60FFFF, E3D_WIRE | E3D_UNLIT | E3D_NO_SHADOW);
    else {
        int32_t col = (k->hit_t > 0.7f && ((int)(t * 20.f) & 1)) ? 0xFFFFFF : -1;
        draw_obj(e, m_kart[k->kind][near ? 0 : 1], &m, col, (col >= 0 ? E3D_UNLIT : 0) | (near ? 0 : E3D_NO_SHADOW));
    }
    /* the flame: longer with speed, blue-white with a boost */
    float len = k->stall_t > 0 ? 0.f : 0.25f + 0.4f * clampf(k->v / V_TOP, 0, 1) + (k->boost_t > 0 ? 0.6f : 0.f);
    if (len > 0.05f && near) {
        e3d_mat f = m, r;
        e3d_move(&r, -2.1f, 0.33f, 0.f);
        e3d_mul(&f, &r);
        e3d_scale(&r, len * (0.9f + 0.2f * sinf(t * 50.f)), 0.75f, 0.75f);
        e3d_mul(&f, &r);
        draw_obj(e, m_flame, &f, k->boost_t > 0 ? 0x90E0FF : 0xFFD070, E3D_UNLIT | E3D_NO_SHADOW | E3D_FLAT);
    }
    if (k->shield_t > 0 && (k->shield_t > 1.5f || ((int)(t * 10.f) & 1))) {
        e3d_mat sm = mat_orient(o[0], o[1] + 0.3f, o[2], t * 1.3f, 0, 0, 1.f);
        draw_obj(e, m_shield, &sm, 0x60C0FF, E3D_WIRE | E3D_UNLIT | E3D_NO_SHADOW);
    }
}
