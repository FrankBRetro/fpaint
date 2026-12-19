/*
 * Copyright (c) 2026 Frank Bullen
 * SPDX-License-Identifier: MIT
 * See LICENSE for the full licence text.
 */
/*
 * FPaint - drawing tools. Left button paints with the foreground
 * colour (or the brush), right button with the background colour,
 * as in Deluxe Paint.
 */
#include "fpaint.h"

int g_tool = T_DRAW, g_prevtool = T_DRAW, g_mode = M_MATTE, g_fg = 1, g_bg = 0;
Doc *g_pick_doc;
int g_pick_x, g_pick_y, g_pick_w, g_pick_h;

static unsigned char bmap[256];

void set_tool(int t)
{
    if (t == g_tool)
        return;
    if (t == T_BRUSH && g_tool != T_BRUSH && g_tool != T_PICK)
        g_prevtool = g_tool;
    g_tool = t;
    tools_panel_refresh();
}

/* map custom brush colours onto the target picture's palette */
static void prepare_bmap(Doc *d)
{
    int i;

    for (i = 0; i < 256; i++)
        bmap[i] = (unsigned char)(i < d->img.ncol ? i : 0);
    if (!g_use_custom)
        return;
    if (g_custom.ncol == d->img.ncol &&
        !memcmp(g_custom.pal, d->img.pal, sizeof(RGB) * d->img.ncol))
        return;
    for (i = 0; i < g_custom.ncol; i++)
        bmap[i] = (unsigned char)nearest(d->img.pal, d->img.ncol,
                                         g_custom.pal[i].r, g_custom.pal[i].g,
                                         g_custom.pal[i].b);
}

static void stamp(Doc *d, int x, int y, int right)
{
    Image *im = &d->img;
    Brush *b = g_use_custom ? &g_custom : &g_builtin;
    int mode = g_use_custom ? g_mode : M_COLOR;
    int colour = right ? g_bg : g_fg;
    int ox = x - b->hx, oy = y - b->hy, i, j, x0, x1, y0, y1;

    if (!b->mask)
        return;
    x0 = ox < 0 ? -ox : 0;
    y0 = oy < 0 ? -oy : 0;
    x1 = ox + b->w > im->w ? im->w - ox : b->w;
    y1 = oy + b->h > im->h ? im->h - oy : b->h;
    for (j = y0; j < y1; j++) {
        unsigned char *dst = im->pix + (long)(oy + j) * im->w + ox;
        const unsigned char *m = b->mask + (long)j * b->w;
        const unsigned char *s = b->pix ? b->pix + (long)j * b->w : NULL;
        for (i = x0; i < x1; i++) {
            if (mode == M_REPLACE) {
                dst[i] = right ? (unsigned char)colour : bmap[s[i]];
            } else if (m[i]) {
                if (mode == M_MATTE && !right && s)
                    dst[i] = bmap[s[i]];
                else
                    dst[i] = (unsigned char)colour;
            }
        }
    }
    doc_touch(d, ox, oy, ox + b->w - 1, oy + b->h - 1);
}

static void stamp_mask(Doc *d, const Brush *b, int ox, int oy, int colour)
{
    Image *im = &d->img;
    int i, j;

    for (j = 0; j < b->h; j++) {
        int y = oy + j;
        if (y < 0 || y >= im->h)
            continue;
        for (i = 0; i < b->w; i++) {
            int x = ox + i;
            if (x >= 0 && x < im->w && b->mask[(long)j * b->w + i])
                im->pix[(long)y * im->w + x] = (unsigned char)colour;
        }
    }
    doc_touch(d, ox, oy, ox + b->w - 1, oy + b->h - 1);
}

static void line(Doc *d, int x0, int y0, int x1, int y1, int right)
{
    int dx = x1 > x0 ? x1 - x0 : x0 - x1, sx = x0 < x1 ? 1 : -1;
    int dy = y1 > y0 ? y0 - y1 : y1 - y0, sy = y0 < y1 ? 1 : -1;
    int err = dx + dy, e2;

    for (;;) {
        stamp(d, x0, y0, right);
        if (x0 == x1 && y0 == y1)
            break;
        e2 = 2 * err;
        if (e2 >= dy) { err += dy; x0 += sx; }
        if (e2 <= dx) { err += dx; y0 += sy; }
    }
}

static void hline(Doc *d, int x0, int x1, int y, int c)
{
    Image *im = &d->img;

    if (y < 0 || y >= im->h)
        return;
    if (x0 > x1) { int t = x0; x0 = x1; x1 = t; }
    if (x0 < 0) x0 = 0;
    if (x1 >= im->w) x1 = im->w - 1;
    if (x0 > x1)
        return;
    memset(im->pix + (long)y * im->w + x0, c, x1 - x0 + 1);
    doc_touch(d, x0, y, x1, y);
}

static void plot4(Doc *d, int xc, int yc, long x, long y, int right)
{
    stamp(d, xc + (int)x, yc + (int)y, right);
    stamp(d, xc - (int)x, yc + (int)y, right);
    stamp(d, xc + (int)x, yc - (int)y, right);
    stamp(d, xc - (int)x, yc - (int)y, right);
}

/* midpoint ellipse, stamped with the current brush */
static void ellipse_outline(Doc *d, int xc, int yc, int rx, int ry, int right)
{
    long long rx2, ry2, px, py, p;
    long x = 0, y = ry;

    if (rx == 0 || ry == 0) {
        line(d, xc - rx, yc - ry, xc + rx, yc + ry, right);
        return;
    }
    rx2 = (long long)rx * rx;
    ry2 = (long long)ry * ry;
    px = 0;
    py = 2 * rx2 * y;
    plot4(d, xc, yc, x, y, right);
    p = ry2 - rx2 * ry + rx2 / 4;
    while (px < py) {
        x++;
        px += 2 * ry2;
        if (p < 0)
            p += ry2 + px;
        else {
            y--;
            py -= 2 * rx2;
            p += ry2 + px - py;
        }
        plot4(d, xc, yc, x, y, right);
    }
    p = ry2 * (2 * x + 1) * (2 * x + 1) / 4 + rx2 * (y - 1) * (y - 1) - rx2 * ry2;
    while (y > 0) {
        y--;
        py -= 2 * rx2;
        if (p > 0)
            p += rx2 - py;
        else {
            x++;
            px += 2 * ry2;
            p += rx2 - py + px;
        }
        plot4(d, xc, yc, x, y, right);
    }
}

static void ellipse_fill(Doc *d, int xc, int yc, int rx, int ry, int c)
{
    long long rx2 = (long long)rx * rx, ry2 = (long long)ry * ry;
    int y, x;

    if (ry == 0) {
        hline(d, xc - rx, xc + rx, yc, c);
        return;
    }
    x = rx;
    for (y = 0; y <= ry; y++) {
        /* largest x with x^2/rx^2 + y^2/ry^2 <= 1 */
        while (x > 0 && (long long)x * x * ry2 + (long long)y * y * rx2 > rx2 * ry2)
            x--;
        hline(d, xc - x, xc + x, yc + y, c);
        if (y)
            hline(d, xc - x, xc + x, yc - y, c);
    }
}

static void flood(Doc *d, int x, int y, int c)
{
    Image *im = &d->img;
    unsigned char t;
    long sp = 0, cap = 1024;
    int *stk;

    t = im->pix[(long)y * im->w + x];
    if (t == c)
        return;
    stk = malloc(cap * 2 * sizeof(int));
    if (!stk)
        return;
#define P(xx, yy) im->pix[(long)(yy) * im->w + (xx)]
    stk[sp * 2] = x;
    stk[sp * 2 + 1] = y;
    sp++;
    while (sp > 0) {
        int lx, rx, i, ny, k;
        sp--;
        x = stk[sp * 2];
        y = stk[sp * 2 + 1];
        if (P(x, y) != t)
            continue;
        lx = rx = x;
        while (lx > 0 && P(lx - 1, y) == t) lx--;
        while (rx < im->w - 1 && P(rx + 1, y) == t) rx++;
        memset(&P(lx, y), c, rx - lx + 1);
        doc_touch(d, lx, y, rx, y);
        for (k = 0; k < 2; k++) {
            ny = k ? y + 1 : y - 1;
            if (ny < 0 || ny >= im->h)
                continue;
            for (i = lx; i <= rx; i++) {
                if (P(i, ny) == t && (i == lx || P(i - 1, ny) != t)) {
                    if (sp >= cap) {
                        int *n = realloc(stk, cap * 4 * sizeof(int));
                        if (!n) {
                            free(stk);
                            return;
                        }
                        stk = n;
                        cap *= 2;
                    }
                    stk[sp * 2] = i;
                    stk[sp * 2 + 1] = ny;
                    sp++;
                }
            }
        }
    }
#undef P
    free(stk);
}

/* ---------- rubber banding ---------- */

enum { RB_LINE, RB_RECT, RB_OVAL };

static void set_work_clip(Doc *d)
{
    GRECT wk;
    short pxy[4];

    doc_get_work(d, &wk);
    rc_intersect(&g_desk, &wk);
    pxy[0] = wk.g_x; pxy[1] = wk.g_y;
    pxy[2] = wk.g_x + wk.g_w - 1; pxy[3] = wk.g_y + wk.g_h - 1;
    vs_clip(g_vh, 1, pxy);
}

static void clip_off(void)
{
    short z[4] = { 0, 0, 0, 0 };

    vs_clip(g_vh, 0, z);
}

static void xor_shape(Doc *d, int kind, int x0, int y0, int x1, int y1)
{
    short a, b, c, e, p[10], h = (short)(d->zoom / 2);

    doc_img_to_screen(d, x0, y0, &a, &b);
    doc_img_to_screen(d, x1, y1, &c, &e);
    a += h; b += h; c += h; e += h;
    vswr_mode(g_vh, MD_XOR);
    vsl_color(g_vh, 1);
    vsl_width(g_vh, 1);
    vsl_type(g_vh, 1);
    switch (kind) {
    case RB_LINE:
        p[0] = a; p[1] = b; p[2] = c; p[3] = e;
        v_pline(g_vh, 2, p);
        break;
    case RB_RECT:
        p[0] = a; p[1] = b; p[2] = c; p[3] = b; p[4] = c; p[5] = e;
        p[6] = a; p[7] = e; p[8] = a; p[9] = b + (e > b ? 1 : e < b ? -1 : 0);
        v_pline(g_vh, 5, p);
        break;
    case RB_OVAL: {
        short rx = c > a ? c - a : a - c, ry = e > b ? e - b : b - e;
        if (rx && ry)
            v_ellarc(g_vh, a, b, rx, ry, 0, 3600);
        else {
            p[0] = a - rx; p[1] = b - ry; p[2] = a + rx; p[3] = b + ry;
            v_pline(g_vh, 2, p);
        }
        break;
    }
    }
    vswr_mode(g_vh, MD_REPLACE);
}

static void show_size(Doc *d, int kind, int x0, int y0, int x1, int y1)
{
    char buf[64];
    int w = x1 - x0, h = y1 - y0;

    if (w < 0) w = -w;
    if (h < 0) h = -h;
    if (kind == RB_OVAL)
        sprintf(buf, " %d,%d   radius %d x %d", x0, y0, w, h);
    else if (kind == RB_RECT)
        sprintf(buf, " %d,%d   size %d x %d", x0, y0, w + 1, h + 1);
    else
        sprintf(buf, " %d,%d to %d,%d", x0, y0, x1, y1);
    doc_info_text(d, buf);
}

static void rubber(Doc *d, int kind, int x0, int y0, int *px1, int *py1, short btn)
{
    short mx, my, mb, ks;
    int x1 = x0, y1 = y0, nx, ny;

    set_work_clip(d);
    graf_mouse(M_OFF, NULL);
    xor_shape(d, kind, x0, y0, x1, y1);
    graf_mouse(M_ON, NULL);
    for (;;) {
        graf_mkstate(&mx, &my, &mb, &ks);
        if (!(mb & btn))
            break;
        doc_screen_to_img_raw(d, mx, my, &nx, &ny);
        if (nx != x1 || ny != y1) {
            graf_mouse(M_OFF, NULL);
            xor_shape(d, kind, x0, y0, x1, y1);
            x1 = nx;
            y1 = ny;
            xor_shape(d, kind, x0, y0, x1, y1);
            graf_mouse(M_ON, NULL);
            show_size(d, kind, x0, y0, x1, y1);
        } else
            evnt_timer(10L);
    }
    graf_mouse(M_OFF, NULL);
    xor_shape(d, kind, x0, y0, x1, y1);
    graf_mouse(M_ON, NULL);
    clip_off();
    *px1 = x1;
    *py1 = y1;
}

/* follow the mouse with a fixed-size box until the button is released */
static void place_box(Doc *d, int w, int h, int *px, int *py, short btn)
{
    short mx, my, mb, ks;
    int x = *px, y = *py, nx, ny;

    set_work_clip(d);
    graf_mouse(M_OFF, NULL);
    xor_shape(d, RB_RECT, x, y, x + w - 1, y + h - 1);
    graf_mouse(M_ON, NULL);
    for (;;) {
        graf_mkstate(&mx, &my, &mb, &ks);
        if (!(mb & btn))
            break;
        doc_screen_to_img_raw(d, mx, my, &nx, &ny);
        if (nx != x || ny != y) {
            graf_mouse(M_OFF, NULL);
            xor_shape(d, RB_RECT, x, y, x + w - 1, y + h - 1);
            x = nx;
            y = ny;
            xor_shape(d, RB_RECT, x, y, x + w - 1, y + h - 1);
            graf_mouse(M_ON, NULL);
        } else
            evnt_timer(10L);
    }
    graf_mouse(M_OFF, NULL);
    xor_shape(d, RB_RECT, x, y, x + w - 1, y + h - 1);
    graf_mouse(M_ON, NULL);
    clip_off();
    *px = x;
    *py = y;
}

static void grab_brush(Doc *d, int x0, int y0, int x1, int y1, int cut)
{
    int t;

    if (x0 > x1) { t = x0; x0 = x1; x1 = t; }
    if (y0 > y1) { t = y0; y0 = y1; y1 = t; }
    if (x0 < 0) x0 = 0;
    if (y0 < 0) y0 = 0;
    if (x1 >= d->img.w) x1 = d->img.w - 1;
    if (y1 >= d->img.h) y1 = d->img.h - 1;
    if (x0 > x1 || y0 > y1)
        return;
    if (!brush_from_image(&g_custom, &d->img, x0, y0, x1 - x0 + 1,
                          y1 - y0 + 1, g_bg)) {
        msg_show("Not enough memory|for that brush.");
        return;
    }
    g_use_custom = 1;
    g_pick_doc = d;
    g_pick_x = x0;
    g_pick_y = y0;
    g_pick_w = x1 - x0 + 1;
    g_pick_h = y1 - y0 + 1;
    if (cut) {
        doc_snapshot(d);
        for (t = y0; t <= y1; t++)
            hline(d, x0, x1, t, g_bg);
        doc_set_dirty(d, 1);
    }
    brush_custom_changed();
    set_tool(g_prevtool);
}

void tool_click(Doc *d, short mx, short my, short mb, short ks)
{
    int x, y, x1, y1, right = (mb & 2) != 0, changed = 0;
    short btn = right ? 2 : 1, nmx, nmy, nmb;

    (void)ks;
    if (!doc_screen_to_img(d, mx, my, &x, &y))
        return;
    prepare_bmap(d);
    wind_update(BEG_UPDATE);
    wind_update(BEG_MCTRL);

    switch (g_tool) {
    case T_PICK:
        if (right)
            g_bg = d->img.pix[(long)y * d->img.w + x];
        else
            g_fg = d->img.pix[(long)y * d->img.w + x];
        palette_panel_refresh();
        break;

    case T_DOT:
    case T_DRAW: {
        int lx = x, ly = y, nx, ny;
        doc_snapshot(d);
        stamp(d, x, y, right);
        doc_flush(d);
        changed = 1;
        for (;;) {
            graf_mkstate(&nmx, &nmy, &nmb, &ks);
            if (!(nmb & btn))
                break;
            doc_screen_to_img_raw(d, nmx, nmy, &nx, &ny);
            if (nx != lx || ny != ly) {
                if (g_tool == T_DRAW)
                    line(d, lx, ly, nx, ny, right);
                else
                    stamp(d, nx, ny, right);
                lx = nx;
                ly = ny;
                doc_flush(d);
                doc_info(d, nx, ny);
            } else
                evnt_timer(5L);
        }
        break;
    }

    case T_LINE:
        rubber(d, RB_LINE, x, y, &x1, &y1, btn);
        doc_snapshot(d);
        line(d, x, y, x1, y1, right);
        changed = 1;
        break;

    case T_RECT:
        rubber(d, RB_RECT, x, y, &x1, &y1, btn);
        doc_snapshot(d);
        line(d, x, y, x1, y, right);
        line(d, x1, y, x1, y1, right);
        line(d, x1, y1, x, y1, right);
        line(d, x, y1, x, y, right);
        changed = 1;
        break;

    case T_FRECT: {
        int j, a, b;
        rubber(d, RB_RECT, x, y, &x1, &y1, btn);
        doc_snapshot(d);
        a = y < y1 ? y : y1;
        b = y < y1 ? y1 : y;
        for (j = a; j <= b; j++)
            hline(d, x, x1, j, right ? g_bg : g_fg);
        changed = 1;
        break;
    }

    case T_OVAL:
    case T_FOVAL: {
        int rx, ry;
        rubber(d, RB_OVAL, x, y, &x1, &y1, btn);
        rx = x1 > x ? x1 - x : x - x1;
        ry = y1 > y ? y1 - y : y - y1;
        doc_snapshot(d);
        if (g_tool == T_OVAL)
            ellipse_outline(d, x, y, rx, ry, right);
        else
            ellipse_fill(d, x, y, rx, ry, right ? g_bg : g_fg);
        changed = 1;
        break;
    }

    case T_FILL:
        doc_snapshot(d);
        flood(d, x, y, right ? g_bg : g_fg);
        changed = 1;
        break;

    case T_AIR: {
        int r = g_use_custom ? 12 : 4 + g_bsize * 3, k, ax, ay, nx = x, ny = y;
        doc_snapshot(d);
        changed = 1;
        for (;;) {
            graf_mkstate(&nmx, &nmy, &nmb, &ks);
            if (!(nmb & btn))
                break;
            doc_screen_to_img_raw(d, nmx, nmy, &nx, &ny);
            for (k = 0; k < 4; k++) {
                ax = rand() % (2 * r + 1) - r;
                ay = rand() % (2 * r + 1) - r;
                if (ax * ax + ay * ay <= r * r)
                    stamp(d, nx + ax, ny + ay, right);
            }
            doc_flush(d);
            evnt_timer(15L);
        }
        break;
    }

    case T_TEXT: {
        Brush *tb = text_brush(d);
        if (!tb)
            break;
        place_box(d, tb->w, tb->h, &x, &y, btn);
        doc_snapshot(d);
        stamp_mask(d, tb, x, y, right ? g_bg : g_fg);
        changed = 1;
        break;
    }

    case T_BRUSH:
        rubber(d, RB_RECT, x, y, &x1, &y1, btn);
        doc_flush(d);
        wind_update(END_MCTRL);
        wind_update(END_UPDATE);
        grab_brush(d, x, y, x1, y1, right);
        doc_flush(d);
        doc_info(d, x1, y1);
        return;
    }

    doc_flush(d);
    wind_update(END_MCTRL);
    wind_update(END_UPDATE);
    if (changed)
        doc_set_dirty(d, 1);
}
