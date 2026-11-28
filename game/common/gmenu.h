/*
 * gmenu.h: the games' own menu, drawn over the last frame (header only; include it once).
 *
 * Rows are actions ("Resume", "Save game") or settings ("Sound: on / off"). Up/down picks a
 * row; left/right changes a setting (the left stick too); A or X on an action row chooses it,
 * on a setting row it closes the menu; B / START / SELECT close it. Touch: a tap on an action
 * row chooses it, on a setting row its left or right third changes it, outside the box closes.
 * Settings change in place (*row.val); the caller saves them when gm_menu returns.
 *
 *   static const char *const onoff[] = { "OFF", "ON" };
 *   int snd = g_sound_on;
 *   gm_row_t rows[] = { GM_ACT("RESUME"), GM_OPT("SOUND", onoff, 2, &snd), GM_ACT("EXIT") };
 *   int r = gm_menu(&ctx, "VOIDMARCH", rows, 3, 0);    // row index, or -1 = closed
 *
 * The caller has stopped its own presenting: gm_menu presents with papp_disp_present_ext.
 * Text is upper case (the engine's font has no lower case, < or >).
 */
#pragma once

#include "papp/papp.h"
#include "e3d.h"

#include <stdlib.h>
#include <string.h>

typedef struct {
    const char *label;
    const char *const *opts;    /* NULL = an action row */
    int nopts;
    int *val;                   /* index into opts */
} gm_row_t;

typedef struct {
    papp_surface_t *surf;
    int w, h;                   /* the surface: RGB565, stride w */
    const uint16_t *bg;         /* the last frame (drawn darkened behind the box), or NULL */
    void (*click)(int kind);    /* optional sound: 0 = move, 1 = change, 2 = choose */
} gm_ctx_t;

#define GM_ROW_H 22
#define GM_ACT(label)                { (label), NULL, 0, NULL }
#define GM_OPT(label, opts, n, val)  { (label), (opts), (n), (val) }

static void gm_fill(uint16_t *px, int w, int h, int x, int y, int bw, int bh, uint16_t col)
{
    for (int j = y < 0 ? 0 : y; j < y + bh && j < h; j++)
        for (int i = x < 0 ? 0 : x; i < x + bw && i < w; i++)
            px[j * w + i] = col;
}

static void gm_text(uint16_t *px, int w, int h, int x, int y, const char *s, uint16_t col, int scale)
{
    e3d_text(px, w, w, h, x + 1, y + 1, s, 0x0000, scale);
    e3d_text(px, w, w, h, x, y, s, col, scale);
}

static int gm_text_w(const char *s, int scale) { return (int)strlen(s) * 6 * scale - scale; }

static void gm_arrow(uint16_t *px, int w, int h, int x, int y, int dir, uint16_t col)
{
    for (int r = 0; r < 7; r++) {
        int aw = 4 - abs(r - 3);
        gm_fill(px, w, h, dir < 0 ? x + 4 - aw : x, y + r, aw, 1, col);
    }
}

static void gm_draw(const gm_ctx_t *c, uint16_t *px, const char *title, const gm_row_t *rows, int n, int sel)
{
    int w = c->w, h = c->h;
    if (c->bg) {    /* the frame at 3/8 brightness */
        for (int i = 0; i < w * h; i++) {
            uint32_t v = c->bg[i];
            px[i] = (uint16_t)(((v >> 2) & 0x39E7) + ((v >> 3) & 0x18E3));
        }
    } else
        memset(px, 0, sizeof(uint16_t) * (size_t)(w * h));
    int bw = w - 96 > 220 ? w - 96 : 220, x0 = (w - bw) / 2, y0 = (h - n * GM_ROW_H) / 2 + 8;
    if (title)
        gm_text(px, w, h, (w - gm_text_w(title, 2)) / 2, y0 - 26, title, 0xFFFF, 2);
    for (int i = 0; i < n; i++) {
        int y = y0 + i * GM_ROW_H, ty = y + (GM_ROW_H - 4 - 8) / 2;
        bool on = i == sel;
        gm_fill(px, w, h, x0, y, bw, GM_ROW_H - 4, on ? 0x2A7F : 0x18C6);
        uint16_t col = on ? 0xFFFF : 0xBDF7;
        if (!rows[i].opts) {
            gm_text(px, w, h, (w - gm_text_w(rows[i].label, 1)) / 2, ty, rows[i].label, col, 1);
            continue;
        }
        const char *v = rows[i].opts[*rows[i].val];
        int xr = x0 + bw - 20;
        gm_text(px, w, h, x0 + 8, ty, rows[i].label, col, 1);
        gm_text(px, w, h, xr - gm_text_w(v, 1), ty, v, on ? 0xFE60 : col, 1);
        if (on) {
            gm_arrow(px, w, h, xr - gm_text_w(v, 1) - 10, ty, -1, 0xFE60);
            gm_arrow(px, w, h, xr + 6, ty, 1, 0xFE60);
        }
    }
    bool opts = false;
    for (int i = 0; i < n; i++)
        opts |= rows[i].opts != NULL;
    const char *hint = opts ? "UP/DOWN PICK   LEFT/RIGHT CHANGE   A OR X OK" : "UP/DOWN PICK   A OR X OK";
    gm_text(px, w, h, (w - gm_text_w(hint, 1)) / 2, y0 + n * GM_ROW_H + 4, hint, 0xA534, 1);
}

static void gm_change(const gm_ctx_t *c, gm_row_t *r, int dir)
{
    if (!r->opts || r->nopts < 2)
        return;
    *r->val = (*r->val + dir + r->nopts) % r->nopts;
    if (c->click)
        c->click(1);
}

/* returns the action row chosen, or -1 when closed */
static int gm_menu(const gm_ctx_t *c, const char *title, gm_row_t *rows, int n, int sel)
{
    uint16_t *px = papp_alloc(sizeof(uint16_t) * (size_t)(c->w * c->h), PAPP_MEM_LARGE | PAPP_MEM_DMA, 64);
    if (!px)
        return -1;
    if (sel < 0 || sel >= n)
        sel = 0;
    papp_gamepad_t pad = { 0 };
    uint32_t prev = papp_input_gamepad(0, &pad) ? pad.buttons : 0;   /* what is held now doesn't count */
    int ydir0 = 0, xdir0 = 0, touch_n = 1, result = -2;
    bool dirty = true;
    int bw = c->w - 96 > 220 ? c->w - 96 : 220, x0 = (c->w - bw) / 2, y0 = (c->h - n * GM_ROW_H) / 2 + 8;
    while (result == -2 && !papp_exit_requested()) {
        uint32_t held = papp_input_gamepad(0, &pad) ? pad.buttons : 0;
        uint32_t press = held & ~prev;
        prev = held;
        int ydir = pad.ly < -20000 ? -1 : pad.ly > 20000 ? 1 : 0, xdir = pad.lx < -20000 ? -1 : pad.lx > 20000 ? 1 : 0;
        if (ydir && ydir != ydir0)
            press |= ydir < 0 ? PAPP_BTN_UP : PAPP_BTN_DOWN;
        if (xdir && xdir != xdir0)
            press |= xdir < 0 ? PAPP_BTN_LEFT : PAPP_BTN_RIGHT;
        ydir0 = ydir;
        xdir0 = xdir;
        if (press & (PAPP_BTN_UP | PAPP_BTN_DOWN)) {
            sel = (sel + (press & PAPP_BTN_UP ? n - 1 : 1)) % n;
            if (c->click)
                c->click(0);
            dirty = true;
        }
        if (press & (PAPP_BTN_LEFT | PAPP_BTN_RIGHT)) {
            gm_change(c, &rows[sel], press & PAPP_BTN_LEFT ? -1 : 1);
            dirty = true;
        }
        if (press & (PAPP_BTN_A | PAPP_BTN_X))
            result = rows[sel].opts ? -1 : sel;
        else if (press & (PAPP_BTN_B | PAPP_BTN_START | PAPP_BTN_SELECT))
            result = -1;
        papp_touch_point_t tp[1];
        int tn = papp_disp_touch(c->surf, tp, 1);
        if (tn > 0 && touch_n == 0 && result == -2) {
            int i = (tp[0].y - y0) / GM_ROW_H;
            if (tp[0].y >= y0 && i < n && tp[0].x >= x0 && tp[0].x < x0 + bw) {
                sel = i;
                if (!rows[i].opts)
                    result = i;
                else if (tp[0].x < x0 + bw / 3)
                    gm_change(c, &rows[i], -1);
                else if (tp[0].x >= x0 + bw - bw / 3)
                    gm_change(c, &rows[i], 1);
                dirty = true;
            } else if (tp[0].y < y0 - 10 || tp[0].y > y0 + n * GM_ROW_H + 10)
                result = -1;
        }
        touch_n = tn > 0 ? tn : 0;
        if (dirty) {
            gm_draw(c, px, title, rows, n, sel);
            papp_disp_present_ext(c->surf, px);
            dirty = false;
        } else
            papp_delay_ms(15);
    }
    if (result >= 0 && c->click)
        c->click(2);
    papp_free(px);
    papp_input_flush();
    return result < 0 ? -1 : result;
}
