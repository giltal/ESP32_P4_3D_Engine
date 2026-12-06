/*
 * Space Karting: the bonuses.
 *
 * Pods hang in rows across the canyon; flying through one gives a bonus (up to MAX_HELD are
 * held; L1/R1 pick one, B or Y uses it, X (braking) + B uses it backwards). What a pod gives depends on the
 * place: the leader gets defences, the back of the field gets the strong ones. A pod comes back
 * 3 s after it was taken.
 *
 * A new bonus = a new IT_ value, a row in k_items[] (name, colour, chances, use function), its
 * HUD icon in item_icon() and, if it leaves something in the air, an OB_ type in items_step().
 */
#include "sk.h"

static void use_seeker(int i, bool back);
static void use_mine(int i, bool back);
static void use_shield(int i, bool back) { (void)back; g_w.k[i].shield_t = 8.f; }
static void use_boost(int i, bool back)
{
    (void)back;
    g_w.k[i].boost_t = 1.7f;
    g_w.k[i].boost_lv = 1.f;
}
static void use_magnet(int i, bool back) { (void)back; g_w.k[i].magnet_t = 3.5f; }
static void use_flares(int i, bool back);
static void use_well(int i, bool back);
static void use_phase(int i, bool back) { (void)back; g_w.k[i].phase_t = 3.f; }

const item_def_t k_items[IT_COUNT] = {
    [IT_NONE]   = { "", 0, { 0, 0, 0, 0 }, NULL },
    [IT_SEEKER] = { "SEEKER", 0x07FF, { 2, 5, 6, 6 }, use_seeker },
    [IT_MINE]   = { "EMP MINE", 0xF800, { 6, 4, 3, 1 }, use_mine },
    [IT_SHIELD] = { "AEGIS", 0x4C9F, { 6, 4, 3, 2 }, use_shield },
    [IT_BOOST]  = { "ION BOOST", 0xFFE0, { 1, 4, 6, 8 }, use_boost },
    [IT_MAGNET] = { "MAGNET", 0xFB2C, { 0, 2, 4, 6 }, use_magnet },
    [IT_FLARES] = { "FLARES", 0xFD20, { 5, 5, 4, 3 }, use_flares },
    [IT_WELL]   = { "GRAV WELL", 0xB01F, { 4, 3, 2, 1 }, use_well },
    [IT_PHASE]  = { "PHASE", 0xBFFF, { 1, 2, 3, 4 }, use_phase },
};

void items_reset(void)
{
    memset(g_w.obj, 0, sizeof(g_w.obj));
    memset(g_w.pod_t, 0, sizeof(g_w.pod_t));
}

void items_give(int i)
{
    kart_t *k = &g_w.k[i];
    if (k->nheld >= MAX_HELD)
        return;
    int g = (k->place - 1) * 4 / (g_w.nk > 0 ? g_w.nk : 1);
    g = g < 0 ? 0 : g > 3 ? 3 : g;
    int total = 0;
    for (int t = 1; t < IT_COUNT; t++)
        total += k_items[t].weight[g];
    int r = (int)(w_rand() % (uint32_t)total), t = 1;
    for (; t < IT_COUNT - 1; t++) {
        r -= k_items[t].weight[g];
        if (r < 0)
            break;
    }
    k->held[k->nheld++] = (uint8_t)t;
    if (k->nheld == 1)
        k->sel = 0;
    ev_push(EV_PICK, i, t, 0);
}

void items_use(int i, bool back)
{
    kart_t *k = &g_w.k[i];
    if (k->nheld <= 0)
        return;
    int s = k->sel < k->nheld ? k->sel : 0, t = k->held[s];
    for (int j = s; j + 1 < k->nheld; j++)
        k->held[j] = k->held[j + 1];
    k->nheld--;
    k->held[k->nheld] = IT_NONE;
    if (k->sel >= k->nheld)
        k->sel = k->nheld > 0 ? k->nheld - 1 : 0;
    if (k_items[t].use)
        k_items[t].use(i, back);
    ev_push(EV_USE, i, t, back);
}

static obj_t *new_obj(int type, int owner)
{
    for (int i = 0; i < MAX_OBJ; i++)
        if (!g_w.obj[i].on) {
            obj_t *o = &g_w.obj[i];
            memset(o, 0, sizeof(*o));
            o->on = 1;
            o->type = (uint8_t)type;
            o->owner = (uint8_t)owner;
            o->target = 255;
            return o;
        }
    return NULL;
}

static void kart_dir(const kart_t *k, float h, float f[3])
{
    f[0] = cosf(h) * cosf(k->p);
    f[1] = sinf(k->p);
    f[2] = sinf(h) * cosf(k->p);
}

/* the nearest kart ahead within range (by race distance), or -1 */
static int kart_ahead(int i, float range)
{
    const kart_t *k = &g_w.k[i];
    int best = -1;
    float bd = range;
    for (int j = 0; j < g_w.nk; j++) {
        if (j == i || g_w.k[j].done)
            continue;
        float d = g_w.k[j].prog - k->prog;
        if (d > 0 && d < bd) {
            bd = d;
            best = j;
        }
    }
    return best;
}

static void use_seeker(int i, bool back)
{
    const kart_t *k = &g_w.k[i];
    obj_t *o = new_obj(OB_SEEKER, i);
    if (!o)
        return;
    float f[3];
    kart_dir(k, back ? k->h + PI_F : k->h, f);
    f[1] = 0;
    float sp = back ? 40.f : k->v + 45.f;
    for (int a = 0; a < 3; a++) {
        o->p[a] = (a == 0 ? k->x : a == 1 ? k->y : k->z) + f[a] * 3.f;
        o->v[a] = f[a] * sp;
    }
    o->life = back ? 3.f : 5.f;
    o->target = back ? 255 : (uint8_t)(kart_ahead(i, 500.f) & 0xFF);
}

static void use_flares(int i, bool back)
{
    const kart_t *k = &g_w.k[i];
    for (int n = -1; n <= 1; n++) {
        obj_t *o = new_obj(OB_FLARE, i);
        if (!o)
            return;
        float f[3];
        kart_dir(k, (back ? k->h + PI_F : k->h) + 0.16f * (float)n, f);
        float sp = back ? 45.f : k->v + 70.f;
        for (int a = 0; a < 3; a++) {
            o->p[a] = (a == 0 ? k->x : a == 1 ? k->y : k->z) + f[a] * 3.f;
            o->v[a] = f[a] * sp;
        }
        o->life = 1.8f;
    }
}

/* mines and wells: dropped behind, or with Y lobbed 40 m ahead */
static void drop(int i, int type, bool ahead, float life)
{
    const kart_t *k = &g_w.k[i];
    obj_t *o = new_obj(type, i);
    if (!o)
        return;
    float d = ahead ? 40.f : -5.f;
    o->p[0] = k->x + cosf(k->h) * d;
    o->p[1] = k->y;
    o->p[2] = k->z + sinf(k->h) * d;
    o->life = life;
}
static void use_mine(int i, bool back) { drop(i, OB_MINE, back, 25.f); }
static void use_well(int i, bool back) { drop(i, OB_WELL, back, 7.f); }

void items_step(float dt)
{
    /* pods */
    for (int p = 0; p < g_tr.npod; p++) {
        if (g_w.pod_t[p] > 0) {
            g_w.pod_t[p] -= dt;
            continue;
        }
        const pod_t *pd = &g_tr.pod[p];
        for (int i = 0; i < g_w.nk; i++) {
            kart_t *k = &g_w.k[i];
            float dx = wrapx(pd->x - k->x), dy = pd->y - k->y, dz = pd->z - k->z;
            if (dx * dx + dy * dy + dz * dz < 3.8f * 3.8f) {
                g_w.pod_t[p] = 3.f;
                if (g_w.state == RS_RACE && !k->done)
                    items_give(i);
                break;
            }
        }
    }
    /* the magnet: pulled toward the kart ahead, which is held back a little */
    for (int i = 0; i < g_w.nk; i++) {
        kart_t *k = &g_w.k[i];
        if (k->magnet_t <= 0)
            continue;
        int t = kart_ahead(i, 160.f);
        if (t < 0)
            continue;
        kart_t *q = &g_w.k[t];
        float d[3] = { wrapx(q->x - k->x), q->y - k->y, q->z - k->z };
        float n = sqrtf(d[0] * d[0] + d[1] * d[1] + d[2] * d[2]) + 0.01f;
        for (int a = 0; a < 3; a++)
            k->kv[a] += d[a] / n * 20.f * dt;
        if (q->shield_t <= 0 && q->phase_t <= 0)
            q->v -= q->v * 0.22f * dt;
    }
    /* things in the air */
    for (int n = 0; n < MAX_OBJ; n++) {
        obj_t *o = &g_w.obj[n];
        if (!o->on)
            continue;
        o->life -= dt;
        if (o->life <= 0) {
            o->on = 0;
            continue;
        }
        if (o->type == OB_SEEKER && o->target < g_w.nk) {
            const kart_t *q = &g_w.k[o->target];
            float d[3] = { wrapx(q->x - o->p[0]), q->y - o->p[1], q->z - o->p[2] };
            float dn = sqrtf(d[0] * d[0] + d[1] * d[1] + d[2] * d[2]) + 0.01f;
            float sp = sqrtf(o->v[0] * o->v[0] + o->v[1] * o->v[1] + o->v[2] * o->v[2]);
            sp = fminf(sp + 30.f * dt, q->v + 40.f);
            float turn = fminf(1.f, 3.f * dt);
            for (int a = 0; a < 3; a++)
                o->v[a] += (d[a] / dn * sp - o->v[a]) * turn;
        }
        if (o->type == OB_SEEKER || o->type == OB_FLARE) {
            for (int a = 0; a < 3; a++)
                o->p[a] += o->v[a] * dt;
            o->p[0] = wrap_pos(o->p[0]);
            env_t env;
            trk_env(o->p[0], &env);
            float lat = trk_lat(o->p[0], o->p[2], NULL);
            float lim = env_lat(&env, o->p[1]) + 1.f;
            if (o->type == OB_SEEKER) {
                /* a seeker slides along the rock and keeps chasing */
                if (fabsf(lat) > lim)
                    o->p[2] = trk_z(o->p[0], lat > 0 ? lim : -lim);
                o->p[1] = clampf(o->p[1], 1.f, env.ymax + 1.f);
            } else if (fabsf(lat) > lim || o->p[1] < 0.3f || o->p[1] > env.ymax + 3.f) {
                o->on = 0;
                continue;
            }
        } else if (o->type == OB_MINE)
            o->p[1] += 0.6f * sinf(o->life * 3.f) * dt;
        /* hits */
        float age = (o->type == OB_MINE ? 25.f : o->type == OB_WELL ? 7.f : o->type == OB_SEEKER ? 5.f : 1.8f) - o->life;
        for (int i = 0; i < g_w.nk && o->on; i++) {
            kart_t *k = &g_w.k[i];
            if (i == o->owner && age < (o->type == OB_WELL ? 1.5f : 0.6f))
                continue;
            float d[3] = { wrapx(o->p[0] - k->x), o->p[1] - k->y, o->p[2] - k->z };
            float dd = d[0] * d[0] + d[1] * d[1] + d[2] * d[2];
            if (o->type == OB_WELL) {
                if (dd < 15.f * 15.f && k->phase_t <= 0) {
                    float dn = sqrtf(dd) + 0.01f, pull = 34.f * (1.f - dn / 15.f);
                    for (int a = 0; a < 3; a++)
                        k->kv[a] += d[a] / dn * pull * dt;
                    k->v -= k->v * 0.7f * dt;
                    if (dd < 4.f * 4.f && k->wall_t <= 0) {
                        k->wall_t = 0.5f;
                        ev_push(EV_WELL, i, o->owner, 0);
                    }
                }
                continue;
            }
            float r = o->type == OB_MINE ? 3.2f : o->type == OB_SEEKER ? 2.6f : 2.2f;
            if (dd < r * r && (o->type != OB_MINE || age > 0.5f)) {
                if (o->type == OB_MINE)
                    kart_stall(k, i, 1.3f);
                else
                    kart_hit(k, i, o->owner, o->type == OB_SEEKER ? 1.1f : 0.8f);
                o->on = 0;
            }
        }
    }
}

/* ── Drawing ─────────────────────────────────────────────────────────────── */
static e3d_mesh *m_pod, *m_pod_ring, *m_spark, *m_seeker, *m_flare, *m_mine, *m_well, *m_core;

bool items_make_meshes(void)
{
    b_reset();
    /* the bonus cache: a cut gem, 8 upper and 8 lower facets in four colours, top facets bright */
    {
        static const uint32_t gem[4] = { 0xFF3CC8, 0x3CE6FF, 0xFFD23C, 0x6CFF7A };
        float c0[3] = { 0, 0, 0 };
        int top = b_v(0, 2.3f, 0), bot = b_v(0, -2.3f, 0), g = b_nv();
        for (int i = 0; i < 8; i++) {
            float a = PI2 * (float)i / 8.f, r = (i & 1) ? 1.75f : 1.45f;
            b_v(cosf(a) * r, (i & 1) ? 0.25f : -0.25f, sinf(a) * r);
        }
        for (int i = 0; i < 8; i++) {
            int j = (i + 1) % 8;
            uint32_t col = gem[(i >> 1) & 3];
            b_tri(g + i, g + j, top, shade_rgb(col, (i & 1) ? 1.15f : 0.95f), c0);
            b_tri(g + i, g + j, bot, shade_rgb(col, (i & 1) ? 0.55f : 0.7f), c0);
        }
    }
    m_pod = b_bake(1.f);
    b_reset();
    b_ring(2.9f, 0.16f, 18, 0xFFFFFF, 0xB0B0B0);
    m_pod_ring = b_bake(1.f);
    b_reset();
    {
        float c0[3] = { 0, 0, 0 };
        int v0 = b_v(0.35f, 0, 0), v1 = b_v(-0.35f, 0, 0), v2 = b_v(0, 0.35f, 0), v3 = b_v(0, -0.35f, 0),
            v4 = b_v(0, 0, 0.35f), v5 = b_v(0, 0, -0.35f);
        int ax[2] = { v0, v1 }, ay[2] = { v2, v3 }, az[2] = { v4, v5 };
        for (int i = 0; i < 8; i++)
            b_tri(ax[i & 1], ay[(i >> 1) & 1], az[i >> 2], 0xFFFFFF, c0);
    }
    m_spark = b_bake(1.f);
    b_reset();
    b_sphere(0, 0, 0, 0.8f, 8, 5, 0xFFFFFF, 0xC0F0FF);
    m_seeker = b_bake(60.f);
    b_reset();
    b_box(-1.2f, -0.18f, -0.18f, 1.2f, 0.18f, 0.18f, 0xFFFFFF);
    m_flare = b_bake(1.f);
    b_reset();
    b_sphere(0, 0, 0, 1.1f, 8, 6, 0x30343C, 0x40444C);
    for (int a = 0; a < 4; a++) {
        e3d_mat m;
        e3d_rotate(&m, 0, 45.f + 90.f * (float)a, 0);
        b_tf(&m);
        b_box(0.9f, -0.15f, -0.15f, 1.7f, 0.15f, 0.15f, 0x9AA0A8);
        b_tf(NULL);
    }
    b_box(-0.3f, 1.0f, -0.3f, 0.3f, 1.4f, 0.3f, 0xFF2010);
    m_mine = b_bake(40.f);
    b_reset();
    b_ring(6.f, 0.35f, 16, 0xFFFFFF, 0xC0A0FF);
    m_well = b_bake(1.f);
    b_reset();
    b_sphere(0, 0, 0, 1.4f, 8, 5, 0x200830, 0x401060);
    m_core = b_bake(1.f);
    return m_pod && m_pod_ring && m_spark && m_seeker && m_flare && m_mine && m_well && m_core;
}

void items_free_meshes(void)
{
    e3d_mesh *all[] = { m_pod, m_pod_ring, m_spark, m_seeker, m_flare, m_mine, m_well, m_core };
    for (size_t i = 0; i < sizeof(all) / sizeof(all[0]); i++)
        e3d_mesh_free(all[i]);
    m_pod = m_pod_ring = m_spark = m_seeker = m_flare = m_mine = m_well = m_core = NULL;
}

void items_draw(e3d_t *e, float cx, float cz, float cam_h, float t)
{
    float fx = cosf(cam_h), fz = sinf(cam_h);
    e3d_mat m;
    static const uint32_t hue[6] = { 0xFF3CC8, 0xFF8C3C, 0xFFE63C, 0x5CFF7A, 0x3CE6FF, 0x9A6CFF };
    for (int p = 0; p < g_tr.npod; p++) {
        const pod_t *pd = &g_tr.pod[p];
        float dx = wrapx(pd->x - cx), ahead = dx * fx + (pd->z - cz) * fz;
        if (ahead < -4.f || ahead > g_view_d * 0.7f)
            continue;
        float x = cx + dx, ph = (float)p * 1.3f;
        float u = t * 1.5f + (float)p * 0.35f;
        int hi = (int)u;
        uint32_t c = mix_rgb(hue[hi % 6], hue[(hi + 1) % 6], u - (float)hi);
        float pt = g_w.pod_t[p];
        if (pt > 0) {
            /* taken: a burst for 0.45 s (shards fly out, the rings blow up), back after 3 s */
            float b = 3.f - pt;
            if (b > 0.45f)
                continue;
            float k = b / 0.45f;
            for (int r = 0; r < 2; r++) {
                m = mat_orient(x, pd->y, pd->z, ph + (float)r * 1.57f, r ? 0.9f : 0.f, 0, 1.f + 1.6f * k);
                draw_obj(e, m_pod_ring, &m, (int32_t)mix_rgb(0xFFFFFF, c, k), E3D_UNLIT | E3D_NO_SHADOW | E3D_FLAT);
            }
            for (int s = 0; s < 8; s++) {
                float a = PI2 * (float)s / 8.f + ph, d = 1.f + 7.f * k;
                m = mat_orient(x + cosf(a) * d, pd->y + ((s & 1) ? 0.5f : -0.5f) * d, pd->z + sinf(a) * d, a, t * 9.f, 0,
                               1.2f * (1.f - k) + 0.2f);
                draw_obj(e, m_spark, &m, (int32_t)hue[s % 6], E3D_UNLIT | E3D_NO_SHADOW | E3D_FLAT);
            }
            continue;
        }
        float y = pd->y + 0.45f * sinf(t * 2.f + ph);
        /* the gem: spins, rocks, pulses a little */
        m = mat_orient(x, y, pd->z, t * 1.8f + ph, 0.18f * sinf(t * 1.3f + ph), 0, 1.f + 0.06f * sinf(t * 7.f + ph));
        draw_obj(e, m_pod, &m, -1, E3D_UNLIT | E3D_NO_SHADOW);
        /* gyro rings around it, turning against each other, in the chasing colour */
        m = mat_orient(x, y, pd->z, t * 2.6f + ph, 0, t * 1.9f, 1.f);
        draw_obj(e, m_pod_ring, &m, (int32_t)c, E3D_UNLIT | E3D_NO_SHADOW | E3D_FLAT);
        if (ahead > 140.f)
            continue;
        m = mat_orient(x, y, pd->z, -t * 2.1f + ph, 1.2f, -t * 1.4f, 0.86f);
        draw_obj(e, m_pod_ring, &m, (int32_t)mix_rgb(c, 0xFFFFFF, 0.45f), E3D_UNLIT | E3D_NO_SHADOW | E3D_FLAT);
        /* three sparks orbiting on a tilted path */
        for (int s = 0; s < 3; s++) {
            float a = t * 3.4f + PI2 * (float)s / 3.f + ph;
            m = mat_orient(x + cosf(a) * 3.6f, y + sinf(a * 2.f) * 1.1f, pd->z + sinf(a) * 3.6f, a * 2.f, t * 6.f, 0, 1.f);
            draw_obj(e, m_spark, &m, (((int)(t * 12.f) + s) & 1) ? 0xFFFFFF : (int32_t)hue[(hi + 2 * s) % 6],
                     E3D_UNLIT | E3D_NO_SHADOW | E3D_FLAT);
        }
    }
    for (int n = 0; n < MAX_OBJ; n++) {
        const obj_t *o = &g_w.obj[n];
        if (!o->on)
            continue;
        float dx = wrapx(o->p[0] - cx), ahead = dx * fx + (o->p[2] - cz) * fz;
        if (ahead < -6.f || ahead > g_view_d * 0.7f)
            continue;
        float x = cx + dx;
        switch (o->type) {
        case OB_SEEKER:
            m = mat_orient(x, o->p[1], o->p[2], t * 9.f, t * 5.f, 0, 1.f + 0.25f * sinf(t * 30.f));
            draw_obj(e, m_seeker, &m, ((int)(t * 16.f) & 1) ? 0x40FFFF : 0xE0FFFF, E3D_UNLIT | E3D_NO_SHADOW);
            break;
        case OB_FLARE:
            m = mat_orient(x, o->p[1], o->p[2], atan2f(o->v[2], o->v[0]), 0, 0, 1.f);
            draw_obj(e, m_flare, &m, ((int)(t * 20.f) & 1) ? 0xFF8020 : 0xFFE060, E3D_UNLIT | E3D_NO_SHADOW | E3D_FLAT);
            break;
        case OB_MINE:
            m = mat_orient(x, o->p[1], o->p[2], t * 1.1f, 0, 0, 1.f);
            draw_obj(e, m_mine, &m, ((int)(t * 4.f) & 1) ? -1 : 0x505860, 0);
            break;
        case OB_WELL:
            for (int r = 0; r < 2; r++) {
                m = mat_orient(x, o->p[1], o->p[2], t * (r ? -2.f : 2.6f), r ? 1.2f : 0.3f, t * 1.7f, 0.6f + 0.4f * (float)r);
                draw_obj(e, m_well, &m, r ? 0xB060FF : 0xE0C0FF, E3D_UNLIT | E3D_NO_SHADOW | E3D_FLAT);
            }
            m = mat_orient(x, o->p[1], o->p[2], t, 0, 0, 1.f + 0.2f * sinf(t * 8.f));
            draw_obj(e, m_core, &m, -1, E3D_NO_SHADOW | E3D_UNLIT);
            break;
        }
    }
}

/* ── HUD icons, 24 x 24 ──────────────────────────────────────────────────── */
static void disc(uint16_t *px, int cx, int cy, int r, uint16_t col)
{
    for (int y = -r; y <= r; y++) {
        int w = (int)sqrtf((float)(r * r - y * y));
        fill(px, cx - w, cy + y, 2 * w + 1, 1, col);
    }
}
static void ring2(uint16_t *px, int cx, int cy, int r, uint16_t col)
{
    for (int a = 0; a < 48; a++) {
        float an = PI2 * (float)a / 48.f;
        fill(px, cx + (int)(cosf(an) * (float)r), cy + (int)(sinf(an) * (float)r), 2, 2, col);
    }
}

void item_icon(uint16_t *px, int x, int y, int type, bool dim)
{
    uint16_t c = k_items[type].col;
    if (dim)
        c = (uint16_t)((c >> 1) & 0x7BEF);
    int cx = x + 12, cy = y + 12;
    switch (type) {
    case IT_SEEKER:
        disc(px, cx, cy, 5, c);
        ring2(px, cx, cy, 9, c);
        fill(px, cx - 1, y + 1, 2, 4, 0xFFFF);
        break;
    case IT_MINE:
        disc(px, cx, cy, 7, 0x4208);
        fill(px, cx - 10, cy - 1, 20, 3, 0x9CF3);
        fill(px, cx - 1, cy - 10, 3, 20, 0x9CF3);
        disc(px, cx, cy, 6, 0x4208);
        disc(px, cx, cy, 2, c);
        break;
    case IT_SHIELD:
        ring2(px, cx, cy, 10, c);
        ring2(px, cx, cy, 8, c);
        disc(px, cx, cy, 3, c);
        break;
    case IT_BOOST:
        for (int k = 0; k < 2; k++)
            for (int r = 0; r < 8; r++) {
                fill(px, x + 4 + k * 9 + r, y + 4 + r, 4, 1, c);
                fill(px, x + 4 + k * 9 + r, y + 19 - r, 4, 1, c);
            }
        break;
    case IT_MAGNET:
        fill(px, x + 4, y + 3, 5, 14, c);
        fill(px, x + 15, y + 3, 5, 14, c);
        fill(px, x + 4, y + 16, 16, 5, c);
        fill(px, x + 4, y + 3, 5, 4, 0xFFFF);
        fill(px, x + 15, y + 3, 5, 4, 0xFFFF);
        break;
    case IT_FLARES:
        disc(px, cx, y + 5, 3, c);
        disc(px, x + 5, y + 9, 3, c);
        disc(px, x + 19, y + 9, 3, c);
        fill(px, cx - 1, y + 10, 2, 12, 0x8410);
        break;
    case IT_WELL:
        ring2(px, cx, cy, 10, c);
        ring2(px, cx, cy, 6, c);
        disc(px, cx, cy, 2, 0xFFFF);
        break;
    case IT_PHASE:
        for (int k = 0; k < 24; k += 4) {
            fill(px, x + k, y + 6, 2, 2, c);
            fill(px, x + k, y + 17, 2, 2, c);
        }
        fill(px, x + 2, y + 9, 20, 6, (uint16_t)((c >> 1) & 0x7BEF));
        break;
    default:
        break;
    }
}
