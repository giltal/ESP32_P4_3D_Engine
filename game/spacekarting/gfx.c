/* Space Karting: mesh builder and colour helpers (from Gorgewing). */
#include "sk.h"

uint32_t mix_rgb(uint32_t a, uint32_t b, float t)
{
    t = clampf(t, 0, 1);
    int r = (int)((float)(a >> 16) + ((float)(b >> 16) - (float)(a >> 16)) * t);
    int g = (int)((float)((a >> 8) & 255) + ((float)((b >> 8) & 255) - (float)((a >> 8) & 255)) * t);
    int bl = (int)((float)(a & 255) + ((float)(b & 255) - (float)(a & 255)) * t);
    return ((uint32_t)r << 16) | ((uint32_t)g << 8) | (uint32_t)bl;
}
uint32_t shade_rgb(uint32_t c, float k)
{
    int r = (int)fminf(255.f, (float)(c >> 16) * k), g = (int)fminf(255.f, (float)((c >> 8) & 255) * k),
        b = (int)fminf(255.f, (float)(c & 255) * k);
    return ((uint32_t)r << 16) | ((uint32_t)g << 8) | (uint32_t)b;
}

/* ── Mesh building ───────────────────────────────────────────────────────────
 * A builder collects vertices and triangles, then bakes them into an e3d mesh.
 * Triangles are turned to face away from a given inside point. An optional
 * transform moves what is built (b_tf). */
#define BMAX_V 6000
#define BMAX_T 6000
typedef struct {
    int nv, nt;
    float (*pos)[3];
    struct { uint16_t v[3]; uint32_t rgb; } *tri;
    bool use_tf;
    e3d_mat tf;
} builder_t;
static builder_t B;
int b_nv(void) { return B.nv; }
float *b_pos(int i) { return B.pos[i]; }

bool b_init(void)
{
    B.pos = papp_alloc(sizeof(float) * 3 * BMAX_V, PAPP_MEM_LARGE, 4);
    B.tri = papp_alloc(sizeof(B.tri[0]) * BMAX_T, PAPP_MEM_LARGE, 4);
    return B.pos && B.tri;
}
void b_free(void)
{
    papp_free(B.pos);
    papp_free(B.tri);
    B.pos = NULL;
    B.tri = NULL;
}
void b_reset(void)
{
    B.nv = B.nt = 0;
    B.use_tf = false;
}
void b_tf(const e3d_mat *m)
{
    if (m) {
        B.tf = *m;
        B.use_tf = true;
    } else
        B.use_tf = false;
}

int b_v(float x, float y, float z)
{
    if (B.nv >= BMAX_V)
        return BMAX_V - 1;
    float v[3] = { x, y, z };
    if (B.use_tf)
        e3d_apply(&B.tf, v);
    B.pos[B.nv][0] = v[0];
    B.pos[B.nv][1] = v[1];
    B.pos[B.nv][2] = v[2];
    return B.nv++;
}

/* outward from ctr: (v0 - v1) x (v2 - v1) points away from it */
void b_tri(int a, int b, int c, uint32_t rgb, const float ctr_in[3])
{
    if (B.nt >= BMAX_T)
        return;
    float ctr[3] = { ctr_in[0], ctr_in[1], ctr_in[2] };
    if (B.use_tf)
        e3d_apply(&B.tf, ctr);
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
void b_quad(int a, int b, int c, int d, uint32_t rgb, const float ctr[3])
{
    b_tri(a, b, c, rgb, ctr);
    b_tri(a, c, d, rgb, ctr);
}
/* a quad facing along (ox, oy, oz); vertices already built (world coordinates, no transform) */
void b_quad_out(int a, int b, int c, int d, uint32_t rgb, float ox, float oy, float oz)
{
    bool tf = B.use_tf;
    B.use_tf = false;
    float ctr[3] = { (B.pos[a][0] + B.pos[c][0]) * 0.5f - ox * 3.f, (B.pos[a][1] + B.pos[c][1]) * 0.5f - oy * 3.f,
                     (B.pos[a][2] + B.pos[c][2]) * 0.5f - oz * 3.f };
    b_quad(a, b, c, d, rgb, ctr);
    B.use_tf = tf;
}
e3d_mesh *b_bake(float crease)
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

/* a box (x0..x1, y0..y1, z0..z1) */
void b_box(float x0, float y0, float z0, float x1, float y1, float z1, uint32_t rgb)
{
    int v[8];
    for (int i = 0; i < 8; i++)
        v[i] = b_v((i & 1) ? x1 : x0, (i & 2) ? y1 : y0, (i & 4) ? z1 : z0);
    float c[3] = { (x0 + x1) * 0.5f, (y0 + y1) * 0.5f, (z0 + z1) * 0.5f };
    b_quad(v[0], v[1], v[3], v[2], rgb, c);
    b_quad(v[4], v[5], v[7], v[6], rgb, c);
    b_quad(v[0], v[1], v[5], v[4], shade_rgb(rgb, 0.9f), c);
    b_quad(v[2], v[3], v[7], v[6], shade_rgb(rgb, 1.08f), c);
    b_quad(v[0], v[2], v[6], v[4], rgb, c);
    b_quad(v[1], v[3], v[7], v[5], rgb, c);
}

/* a cone standing at (x, y, z): base radius r, height h, seg sides, no base */
void b_cone(float x, float y, float z, float r, float h, int seg, uint32_t rgb, float rot)
{
    int base = B.nv;
    for (int i = 0; i < seg; i++) {
        float a = rot + PI2 * (float)i / (float)seg;
        b_v(x + cosf(a) * r, y, z + sinf(a) * r);
    }
    int tip = b_v(x, y + h, z);
    float c[3] = { x, y + h * 0.3f, z };
    for (int i = 0; i < seg; i++)
        b_tri(base + i, base + (i + 1) % seg, tip, shade_rgb(rgb, 0.9f + 0.2f * (float)(i & 1)), c);
}

/* a prism: a convex side profile (x, y), extruded across z0..z1; side_rgb per profile edge */
void b_prism(const float (*p)[2], int n, float z0, float z1, const uint32_t *side_rgb, uint32_t cap_rgb)
{
    int base = B.nv;
    float cx = 0, cy = 0;
    for (int i = 0; i < n; i++) {
        b_v(p[i][0], p[i][1], z0);
        b_v(p[i][0], p[i][1], z1);
        cx += p[i][0];
        cy += p[i][1];
    }
    float c[3] = { cx / (float)n, cy / (float)n, (z0 + z1) * 0.5f };
    for (int i = 0; i < n; i++) {
        int j = (i + 1) % n;
        b_quad(base + 2 * i, base + 2 * i + 1, base + 2 * j + 1, base + 2 * j, side_rgb[i], c);
    }
    for (int i = 1; i + 1 < n; i++) {
        b_tri(base, base + 2 * i, base + 2 * (i + 1), cap_rgb, c);
        b_tri(base + 1, base + 2 * i + 1, base + 2 * (i + 1) + 1, cap_rgb, c);
    }
}

/* a slab: a convex outline (x, z), extruded from y0 to y1 (wings, tail planes) */
void b_slab(const float (*p)[2], int n, float y0, float y1, uint32_t side, uint32_t top, uint32_t bot)
{
    int base = B.nv;
    float cx = 0, cz = 0;
    for (int i = 0; i < n; i++) {
        b_v(p[i][0], y0, p[i][1]);
        b_v(p[i][0], y1, p[i][1]);
        cx += p[i][0];
        cz += p[i][1];
    }
    float c[3] = { cx / (float)n, (y0 + y1) * 0.5f, cz / (float)n };
    for (int i = 0; i < n; i++) {
        int j = (i + 1) % n;
        b_quad(base + 2 * i, base + 2 * i + 1, base + 2 * j + 1, base + 2 * j, side, c);
    }
    for (int i = 1; i + 1 < n; i++) {
        b_tri(base, base + 2 * i, base + 2 * (i + 1), bot, c);
        b_tri(base + 1, base + 2 * i + 1, base + 2 * (i + 1) + 1, top, c);
    }
}

/* a loft along x: ns stations, each a convex cross-section of k (z, y) points, joined by quads
   coloured per segment and edge (rgb[s * k + j], 0 = no face); cap0 / cap1 close the ends (0 = open) */
void b_loft(const float *xs, int ns, const float (*sec)[2], int k, const uint32_t *rgb, uint32_t cap0,
                   uint32_t cap1)
{
    int base = B.nv;
    for (int st = 0; st < ns; st++)
        for (int j = 0; j < k; j++)
            b_v(xs[st], sec[st * k + j][1], sec[st * k + j][0]);
    for (int st = 0; st + 1 < ns; st++) {
        float cy = 0;
        for (int j = 0; j < k; j++)
            cy += sec[st * k + j][1] + sec[(st + 1) * k + j][1];
        float c[3] = { (xs[st] + xs[st + 1]) * 0.5f, cy / (float)(2 * k), 0 };
        for (int j = 0; j < k; j++) {
            uint32_t col = rgb[st * k + j];
            if (!col)
                continue;
            int j1 = (j + 1) % k;
            b_quad(base + st * k + j, base + st * k + j1, base + (st + 1) * k + j1, base + (st + 1) * k + j, col, c);
        }
    }
    for (int e = 0; e < 2; e++) {
        uint32_t col = e ? cap1 : cap0;
        if (!col)
            continue;
        int st = e ? ns - 1 : 0, o = base + st * k;
        float cy = 0;
        for (int j = 0; j < k; j++)
            cy += sec[st * k + j][1];
        float c[3] = { xs[st] + (e ? -1.f : 1.f) * 0.5f, cy / (float)k, 0 };
        for (int j = 1; j + 1 < k; j++)
            b_tri(o, o + j, o + j + 1, col, c);
    }
}

/* a round loft along x: radius rs and centre height yc at each station, k sides; the upper half
   in top, the lower in bot; nose: the first segment's colour (0 = as the rest) */
#define RMAX_S 8
#define RMAX_K 10
void b_round(const float *xs, const float *rs, const float *yc, int ns, int k, float squash, uint32_t top,
                    uint32_t bot, uint32_t nose, uint32_t cap0, uint32_t cap1)
{
    float sec[RMAX_S * RMAX_K][2];
    uint32_t rgb[RMAX_S * RMAX_K];
    for (int st = 0; st < ns; st++)
        for (int j = 0; j < k; j++) {
            float a = PI2 * (float)j / (float)k;
            sec[st * k + j][0] = rs[st] * cosf(a);
            sec[st * k + j][1] = yc[st] + rs[st] * sinf(a) * squash;
        }
    for (int st = 0; st + 1 < ns; st++)
        for (int j = 0; j < k; j++) {
            float mid = PI2 * ((float)j + 0.5f) / (float)k;
            rgb[st * k + j] = (st == 0 && nose) ? nose : sinf(mid) >= 0 ? top : bot;
        }
    b_loft(xs, ns, sec, k, rgb, cap0, cap1);
}

/* a sphere at (cx, cy, cz): slices round y alternate between colours a and b */
void b_sphere(float cx, float cy, float cz, float r, int sl, int st, uint32_t a, uint32_t b)
{
    int top = b_v(cx, cy + r, cz), bot = b_v(cx, cy - r, cz);
    int ring0 = B.nv;
    for (int i = 1; i < st; i++) {
        float ph = PI_F * (float)i / (float)st, y = cosf(ph) * r, rr = sinf(ph) * r;
        for (int j = 0; j < sl; j++) {
            float t = PI2 * (float)j / (float)sl;
            b_v(cx + cosf(t) * rr, cy + y, cz + sinf(t) * rr);
        }
    }
    float c[3] = { cx, cy, cz };
    for (int j = 0; j < sl; j++) {
        int j1 = (j + 1) % sl;
        uint32_t col = (j & 1) ? a : b;
        b_tri(top, ring0 + j, ring0 + j1, col, c);
        for (int i = 0; i + 2 < st; i++)
            b_quad(ring0 + i * sl + j, ring0 + i * sl + j1, ring0 + (i + 1) * sl + j1, ring0 + (i + 1) * sl + j, col, c);
        b_tri(bot, ring0 + (st - 2) * sl + j, ring0 + (st - 2) * sl + j1, col, c);
    }
}

/* a four-sided spike along an axis (0 x, 1 y, 2 z), from d0 out to d0 + len */
void b_spike(int axis, float sgn, float d0, float len, float r, uint32_t rgb)
{
    int u = (axis + 1) % 3, w = (axis + 2) % 3;
    static const int ring[4] = { 0, 1, 3, 2 };
    int v[4];
    for (int k = 0; k < 4; k++) {
        float p[3] = { 0, 0, 0 };
        p[axis] = sgn * d0;
        p[u] = (ring[k] & 1) ? r : -r;
        p[w] = (ring[k] & 2) ? r : -r;
        v[k] = b_v(p[0], p[1], p[2]);
    }
    float tp[3] = { 0, 0, 0 };
    tp[axis] = sgn * (d0 + len);
    int tip = b_v(tp[0], tp[1], tp[2]);
    float c[3] = { 0, 0, 0 };
    for (int k = 0; k < 4; k++)
        b_tri(v[k], v[(k + 1) % 4], tip, rgb, c);
}

/* model -> world: move, then heading (around y), pitch (around z, nose up), roll (around x) */
e3d_mat mat_orient(float x, float y, float z, float h, float p, float roll, float s)
{
    e3d_mat m, r;
    e3d_move(&m, x, y, z);
    e3d_rotate(&r, 0, h * DEG, 0);
    e3d_mul(&m, &r);
    if (p != 0.f || roll != 0.f) {
        e3d_rotate(&r, roll * DEG, 0, p * DEG);
        e3d_mul(&m, &r);
    }
    if (s != 1.f) {
        e3d_scale(&r, s, s, s);
        e3d_mul(&m, &r);
    }
    return m;
}

void draw_obj(e3d_t *e, const e3d_mesh *mesh, const e3d_mat *m, int32_t rgb, uint32_t flags)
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

/* a hoop in the y-z plane (facing along x): radius r, tube half-thickness t, seg pieces in colours a / b */
void b_ring(float r, float t, int seg, uint32_t a, uint32_t b)
{
    int base = B.nv;
    for (int i = 0; i < seg; i++) {
        float ang = PI2 * (float)i / (float)seg, c = cosf(ang), s = sinf(ang);
        b_v(-t, (r - t) * s, (r - t) * c);
        b_v(t, (r - t) * s, (r - t) * c);
        b_v(t, (r + t) * s, (r + t) * c);
        b_v(-t, (r + t) * s, (r + t) * c);
    }
    for (int i = 0; i < seg; i++) {
        int j = (i + 1) % seg, p = base + 4 * i, q = base + 4 * j;
        float mid = PI2 * ((float)i + 0.5f) / (float)seg;
        float ctr[3] = { 0, r * sinf(mid), r * cosf(mid) };
        uint32_t col = (i & 1) ? a : b;
        for (int k = 0; k < 4; k++)
            b_quad(p + k, p + (k + 1) % 4, q + (k + 1) % 4, q + k, col, ctr);
    }
}
