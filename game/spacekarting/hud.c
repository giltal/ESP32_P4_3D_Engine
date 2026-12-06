/* Space Karting: the HUD and the 2D helpers (from Gorgewing). */
#include "sk.h"

#include <stdio.h>

void text_at(uint16_t *px, int x, int y, const char *s, uint16_t col, int scale)
{
    e3d_text(px, W, W, H, x + 1, y + 1, s, 0x0000, scale);
    e3d_text(px, W, W, H, x, y, s, col, scale);
}
int text_w(const char *s, int scale) { return (int)strlen(s) * 6 * scale - scale; }
void text_c(uint16_t *px, int y, const char *s, uint16_t col, int scale)
{
    text_at(px, (W - text_w(s, scale)) / 2, y, s, col, scale);
}
void text_r(uint16_t *px, int xr, int y, const char *s, uint16_t col, int scale)
{
    text_at(px, xr - text_w(s, scale), y, s, col, scale);
}

/* the HUD draws straight into the frame in PSRAM: clip once per box, then two pixels per
   32-bit access (W is even and the frame 64-byte aligned, so an even x is word aligned) */
typedef uint32_t u32_alias __attribute__((may_alias));
void fill(uint16_t *px, int x, int y, int w, int h, uint16_t col)
{
    int x1 = x + w, y1 = y + h;
    if (x < 0)
        x = 0;
    if (y < 0)
        y = 0;
    if (x1 > W)
        x1 = W;
    if (y1 > H)
        y1 = H;
    uint32_t c2 = col | (uint32_t)col << 16;
    for (int j = y; j < y1; j++) {
        uint16_t *r = px + j * W;
        int i = x;
        if ((i & 1) && i < x1)
            r[i++] = col;
        for (; i + 1 < x1; i += 2)
            *(u32_alias *)(r + i) = c2;
        if (i < x1)
            r[i] = col;
    }
}

/* keep/8 of each channel, two RGB565 pixels at once */
static inline uint32_t shade2(uint32_t v, int keep)
{
    uint32_t o = 0;
    if (keep & 4)
        o += (v >> 1) & 0x7BEF7BEFu;
    if (keep & 2)
        o += (v >> 2) & 0x39E739E7u;
    if (keep & 1)
        o += (v >> 3) & 0x18E318E3u;
    return o;
}

void shade_box(uint16_t *px, int x0, int y0, int x1, int y1, int keep)
{
    if (keep >= 8)
        return;
    if (x0 < 0)
        x0 = 0;
    if (y0 < 0)
        y0 = 0;
    if (x1 > W)
        x1 = W;
    if (y1 > H)
        y1 = H;
    for (int y = y0; y < y1; y++) {
        uint16_t *r = px + y * W;
        int x = x0;
        if ((x & 1) && x < x1) {
            r[x] = (uint16_t)shade2(r[x], keep);
            x++;
        }
        for (; x + 1 < x1; x += 2) {
            u32_alias *p = (u32_alias *)(r + x);
            *p = shade2(*p, keep);
        }
        if (x < x1)
            r[x] = (uint16_t)shade2(r[x], keep);
    }
}

void frame_box(uint16_t *px, int x, int y, int w, int h, uint16_t col)
{
    fill(px, x, y, w, 1, col);
    fill(px, x, y + h - 1, w, 1, col);
    fill(px, x, y, 1, h, col);
    fill(px, x + w - 1, y, 1, h, col);
}

void fmt_time(char *out, int n, float t)
{
    if (t < 0)
        t = 0;
    int cs = (int)(t * 100.f + 0.5f);
    snprintf(out, (size_t)n, "%d:%02d.%02d", cs / 6000, (cs / 100) % 60, cs % 100);
}

static const char *const k_place[5] = { "", "1ST", "2ND", "3RD", "4TH" };

static void meter_v(uint16_t *px, int x, int y0, int y1, float v, uint16_t bar)
{
    shade_box(px, x, y0, x + 32, y1, 4);
    int h = y1 - y0, fh = (int)(clampf(v, 0.f, 1.f) * (float)(h - 4));
    if (fh > 0)
        fill(px, x + 2, y1 - 2 - fh, 28, fh, bar);
    frame_box(px, x, y0, 32, h, 0x8410);
}

void hud_race(uint16_t *px, const hud_t *hu)
{
    const kart_t *k = &g_w.k[hu->view];
    char line[48];
    /* the side bars */
    fill(px, 0, 0, VX - 1, H, 0x1083);
    fill(px, VX - 1, 0, 1, H, 0x31A6);
    fill(px, VR, 0, 1, H, 0x31A6);
    fill(px, VR + 1, 0, W - VR - 1, H, 0x1083);

    /* left: the bonuses held, the speed */
    text_at(px, 3, 3, "BONUS", 0xBDF7, 1);
    for (int s = 0; s < MAX_HELD; s++) {
        int y = 14 + s * 36;
        bool sel = s == k->sel && s < k->nheld;
        shade_box(px, 3, y, 37, y + 34, sel ? 6 : 3);
        frame_box(px, 3, y, 34, 34, sel ? 0xFFE0 : 0x4208);
        if (sel)
            frame_box(px, 4, y + 1, 32, 32, 0xFFE0);
        if (s < k->nheld)
            item_icon(px, 8, y + 5, k->held[s], !sel);
    }
    text_at(px, 4, 124, "L1 R1", 0x7BEF, 1);
    text_at(px, 4 + (32 - text_w("SPD", 1)) / 2, 138, "SPD", 0xBDF7, 1);
    bool boost = k->boost_t > 0;
    meter_v(px, 4, 148, 222, k->v / V_MAX, boost ? 0x07FF : k->v > V_TOP * 0.9f ? 0xFE60 : 0x2C9F);
    snprintf(line, sizeof(line), "%d", (int)(k->v * 3.6f + 0.5f));
    text_at(px, 4 + (32 - text_w(line, 1)) / 2, 227, line, boost ? 0x07FF : 0xFFFF, 1);

    /* right: pause corner, place, lap, the field on the lap, USE */
    shade_box(px, VR + 3, 2, W - 3, 26, 5);
    frame_box(px, VR + 3, 2, W - VR - 6, 24, 0x8410);
    fill(px, VR + 14, 8, 4, 13, 0xC618);
    fill(px, VR + 22, 8, 4, 13, 0xC618);
    text_at(px, VR + 2 + (36 - text_w("POS", 1)) / 2, 31, "POS", 0xBDF7, 1);
    snprintf(line, sizeof(line), "%d", k->place);
    uint16_t pc = k->place == 1 ? 0xFEA0 : k->place == 2 ? 0xC618 : k->place == 3 ? 0xCB00 : 0xFFFF;
    text_at(px, VR + 4, 41, line, pc, 3);
    snprintf(line, sizeof(line), "/%d", g_w.nk);
    text_at(px, VR + 22, 55, line, 0xBDF7, 1);
    text_at(px, VR + 2 + (36 - text_w("LAP", 1)) / 2, 69, "LAP", 0xBDF7, 1);
    int lap = k->lap < 0 ? 1 : k->lap + 1;
    if (lap > g_w.laps)
        lap = g_w.laps;
    snprintf(line, sizeof(line), "%d/%d", lap, g_w.laps);
    text_at(px, VR + 2 + (36 - text_w(line, 1)) / 2, 79, line, 0xFFFF, 1);
    {
        int y0 = 94, y1 = 184, xm = VR + 20;
        fill(px, xm - 1, y0, 3, y1 - y0, 0x4208);
        fill(px, xm - 6, y1, 13, 2, 0xFFFF);
        for (int i = 0; i < g_w.nk; i++) {
            const kart_t *q = &g_w.k[i];
            float f = q->done ? 1.f : q->prog < 0 ? 0.f : kart_prog_lap(q);
            int y = y1 - (int)(f * (float)(y1 - y0));
            int s = i == hu->view ? 4 : 3;
            fill(px, xm - s - (i - 1) * 2, y - s, 2 * s, 2 * s, rgb565(k_drivers[q->kind].body));
            if (i == hu->view)
                frame_box(px, xm - s - (i - 1) * 2 - 1, y - s - 1, 2 * s + 2, 2 * s + 2, 0xFFFF);
        }
    }
    shade_box(px, VR + 3, 190, W - 3, H - 3, hu->use_on ? 8 : 5);
    frame_box(px, VR + 3, 190, W - VR - 6, H - 193, hu->use_on ? 0xFE60 : 0x8410);
    text_at(px, VR + 2 + (36 - text_w("USE", 1)) / 2, 210, "USE", hu->use_on ? 0xFE60 : 0xE71C, 1);

    /* top: the race clock */
    float rt = k->done ? k->finish_t : g_w.race_t;
    fmt_time(line, sizeof(line), g_w.state == RS_RACE || g_w.state == RS_DONE ? rt : 0);
    shade_box(px, VX + 110, 0, VR - 110, 20, 5);
    text_c(px, 3, line, 0xFFFF, 2);
    if (k->best_lap > 0) {
        char b[24], t2[16];
        fmt_time(t2, sizeof(t2), k->best_lap);
        snprintf(b, sizeof(b), "BEST %s", t2);
        text_r(px, VR - 3, 3, b, 0x9FFF, 1);
    }
    if (k->lap >= 0 && !k->done && g_w.state == RS_RACE) {
        char b[24], t2[16];
        fmt_time(t2, sizeof(t2), g_w.race_t - k->lap_start);
        snprintf(b, sizeof(b), "LAP %s", t2);
        text_at(px, VX + 3, 3, b, 0xC618, 1);
    }

    /* the countdown */
    if (g_w.state == RS_COUNT) {
        int n = (int)ceilf(-g_w.race_t);
        snprintf(line, sizeof(line), "%d", n < 1 ? 1 : n);
        text_c(px, 70, line, 0xFFE0, 7);
    } else if (g_w.state == RS_RACE && g_w.race_t < 1.f)
        text_c(px, 70, "GO", 0x07E0, 7);

    /* a seeker coming for this kart */
    for (int n = 0; n < MAX_OBJ; n++) {
        const obj_t *o = &g_w.obj[n];
        if (o->on && o->type == OB_SEEKER && o->target == hu->view && ((int)(hu->t * 6.f) & 1)) {
            text_c(px, 26, "WARNING  SEEKER", 0xF800, 1);
            break;
        }
    }
    if (k->phase_t > 0)
        text_c(px, 38, "PHASE", 0xBFFF, 1);
    else if (k->stall_t > 0)
        text_c(px, 38, "ENGINE STALLED", 0xFD20, 1);
    if (hu->msg_t > 0)
        text_c(px, 52, hu->msg, hu->msg_col, 2);

    if (hu->steer_on) {
        frame_box(px, hu->ax - 20, hu->ay - 20, 40, 40, 0x8410);
        fill(px, hu->fx - 3, hu->fy - 3, 7, 7, 0xFE60);
    }
    if (hu->show_fps) {
        snprintf(line, sizeof(line), "%.0f FPS", (double)hu->fps);
        text_r(px, VR - 3, 14, line, 0x07E0, 1);
    }
    (void)k_place;
}

const char *place_name(int p) { return p >= 1 && p <= 4 ? k_place[p] : ""; }
