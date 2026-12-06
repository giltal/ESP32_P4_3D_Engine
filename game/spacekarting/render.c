/*
 * Space Karting: the camera, the sky and the scene.
 *
 * The camera hangs behind the kart it follows, its heading easing after the kart's, its pitch
 * fixed (the sky is drawn by rows: the horizon row must not move). Everything is drawn relative to
 * the camera's x, wrapped, so the lap has no seam.
 */
#include "sk.h"

e3d_camera g_cam;
#define CAM_BACK  9.f
#define CAM_UP    2.7f
#define CAM_PITCH (-6.f)

static float s_cam_h, s_cam_y;

/* the background: sky with far mesas by heading, haze below the horizon */
#define HILLS 1024
static uint8_t  s_far[HILLS];
static uint16_t s_col[VW];
static uint16_t s_sky[H], s_mesa_c[H];
static uint16_t s_haze;
static int      s_horizon;

void render_track_look(e3d_t *e)
{
    const track_def_t *t = g_trk;
    s_horizon = (int)(H * 0.5f - FOCAL * tanf(-CAM_PITCH * RAD) + 0.5f);
    for (int y = 0; y < H; y++) {
        float u = clampf((float)y / (float)s_horizon, 0, 1);
        s_sky[y] = rgb565(mix_rgb(t->sky_top, t->sky_hz, u * u * u));
        float hz = clampf((float)(s_horizon - y) / 22.f, 0, 1);
        s_mesa_c[y] = rgb565(mix_rgb(mix_rgb(t->mesa, shade_rgb(t->mesa, 0.75f), hz), t->fog, 0.4f));
    }
    s_haze = rgb565(t->fog);
    for (int i = 0; i < HILLS; i++) {
        float a = (float)i / HILLS * PI2;
        float m = sinf(a * 5.f + 0.3f) + 0.5f * sinf(a * 11.f + 1.f) + 0.25f * sinf(a * 23.f);
        float f = m > 0.7f ? 15.f + 2.f * sinf(a * 40.f) : m > 0.5f ? 3.f + (m - 0.5f) * 60.f : 2.f + 1.5f * sinf(a * 13.f);
        s_far[i] = (uint8_t)clampf(f, 1.f, 20.f);
    }
    e3d_params *par = e3d_params_get(e);
    par->fog_rgb565 = rgb565(t->fog);
}

static void bg_columns(float heading_deg)
{
    for (int x = 0; x < VW; x++) {
        float a = heading_deg + atanf(((float)x + 0.5f - VW * 0.5f) / FOCAL) * DEG;
        int i = (int)(a * (HILLS / 360.f)) % HILLS;
        if (i < 0)
            i += HILLS;
        s_col[x] = (uint16_t)i;
    }
}

static void sky_row(uint16_t *row, int y, int w, void *ctx)
{
    (void)ctx;
    if (y >= s_horizon) {
        uint16_t c = s_haze;
        for (int x = 0; x < w; x++)
            row[x] = c;
        return;
    }
    int up = s_horizon - y;
    uint16_t sky = s_sky[y];
    if (up > 20) {
        for (int x = 0; x < w; x++)
            row[x] = sky;
        return;
    }
    uint16_t mc = s_mesa_c[y];
    for (int x = 0; x < w; x++)
        row[x] = s_far[s_col[x]] >= up ? mc : sky;
}

void render_setup(e3d_t *e)
{
    e3d_set_focal(e, FOCAL);
    e3d_set_background_rows(e, sky_row, NULL);
    e3d_params *par = e3d_params_get(e);
    par->shadows = true;
    par->shadow_y = 0.03f;
    par->shadow_dark = 0.55f;
    par->ambient = 0.42f;
    par->diffuse = 0.85f;
    par->specular = 0.3f;
    par->shininess = 12.f;
    par->fog_density = 0.f;
    par->fog_keep_bg = true;
    render_track_look(e);
}

void render_cam_reset(int v)
{
    const kart_t *k = &g_w.k[v];
    s_cam_h = k->h;
    s_cam_y = k->y + CAM_UP;
}

void render_cam_follow(int v, float dt)
{
    const kart_t *k = &g_w.k[v];
    s_cam_h = wrapf(s_cam_h + wrapf(k->h - s_cam_h) * fminf(1.f, 3.6f * dt));
    s_cam_y += (k->y + CAM_UP - s_cam_y) * fminf(1.f, 5.f * dt);
}

bool render_project(const float p[3], float *sx, float *sy, float *depth)
{
    float ch = cosf(g_cam.heading * RAD), sh = sinf(g_cam.heading * RAD);
    float cp = cosf(g_cam.pitch * RAD), sp = sinf(g_cam.pitch * RAD);
    float d[3] = { wrapx(p[0] - g_cam.pos[0]), p[1] - g_cam.pos[1], p[2] - g_cam.pos[2] };
    float dep = d[0] * cp * ch + d[1] * sp + d[2] * cp * sh;
    if (dep < 1.f)
        return false;
    float rx = -d[0] * sh + d[2] * ch;
    float up = -d[0] * sp * ch + d[1] * cp - d[2] * sp * sh;
    *sx = (float)VX + VW * 0.5f + FOCAL * rx / dep;
    *sy = H * 0.5f - FOCAL * up / dep;
    *depth = dep;
    return true;
}

void render_scene(e3d_t *e, int v, float a, bool icon)
{
    const kart_t *k = &g_w.k[v];
    float o[6];
    kart_pose(k, a, k->x, o);
    float ch = cosf(s_cam_h), sh = sinf(s_cam_h);
    g_cam = (e3d_camera){ .pos = { o[0] - ch * CAM_BACK, s_cam_y, o[2] - sh * CAM_BACK }, .heading = s_cam_h * DEG,
                          .pitch = CAM_PITCH };
    /* keep the camera inside the canyon or the tube */
    {
        env_t env;
        trk_env(g_cam.pos[0], &env);
        float lim = env_lat(&env, g_cam.pos[1]) + KART_HALF - 1.2f;
        float cl = trk_lat(g_cam.pos[0], g_cam.pos[2], NULL);
        if (fabsf(cl) > lim)
            g_cam.pos[2] = trk_z(g_cam.pos[0], cl > 0 ? lim : -lim);
        g_cam.pos[1] = clampf(g_cam.pos[1], 1.5f, env.ymax + 1.f);
    }
    if (icon) {
        float hx = cosf(o[3]), hz = sinf(o[3]);
        g_cam = (e3d_camera){ .pos = { o[0] + hx * 6.5f - hz * 2.4f, o[1] + 1.0f, o[2] + hz * 6.5f + hx * 2.4f }, .pitch = -6.f };
        g_cam.heading = atan2f(o[2] - g_cam.pos[2], o[0] - g_cam.pos[0]) * DEG;
    }
    *e3d_cam(e) = g_cam;
    bg_columns(g_cam.heading);
    float cx = g_cam.pos[0], cz = g_cam.pos[2], hr = g_cam.heading * RAD;
    *e3d_light_get(e) = (e3d_light){ .pos = { cx + 260.f, 620.f, cz - 300.f }, .r = 255, .g = 244, .b = 226 };

    trk_draw(e, cx, cz, hr, g_w.race_t, false);
    float fx = cosf(hr), fz = sinf(hr);
    for (int i = 0; i < g_w.nk; i++) {
        const kart_t *q = &g_w.k[i];
        float dx = wrapx(q->x - cx), ahead = dx * fx + (q->z - cz) * fz;
        if (ahead < -4.f || ahead > g_view_d * 0.8f)
            continue;
        kart_draw(e, q, a, cx, ahead < 110.f, g_w.t);
    }
    items_draw(e, cx, cz, hr, g_w.t);
    trk_draw(e, cx, cz, hr, g_w.race_t, true);
}
