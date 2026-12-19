/*
 * Copyright (c) 2026 Frank Bullen
 * SPDX-License-Identifier: MIT
 * See LICENSE for the full licence text.
 */
/*
 * FPaint - brushes: built-in shapes, custom brushes picked up from the
 * picture, flips, rotation, scaling and Deluxe Paint style perspective.
 */
#include "fpaint.h"
#include <math.h>

#ifndef M_PI
#define M_PI 3.14159265358979323846
#endif

int g_bshape = 0, g_bsize = 1, g_use_custom = 0, g_persp_ok = 0;
Brush g_builtin, g_custom, g_persp_src;

void brush_free(Brush *b)
{
    free(b->pix);
    free(b->mask);
    b->pix = b->mask = NULL;
    b->w = b->h = 0;
}

int brush_alloc(Brush *b, int w, int h)
{
    long n = (long)w * h;

    b->pix = calloc(n, 1);
    b->mask = calloc(n, 1);
    if (!b->pix || !b->mask) {
        brush_free(b);
        return 0;
    }
    b->w = w;
    b->h = h;
    b->hx = w / 2;
    b->hy = h / 2;
    return 1;
}

int brush_copy(Brush *dst, const Brush *src)
{
    Brush t = *src;
    long n = (long)src->w * src->h;

    t.pix = t.mask = NULL;
    if (!src->mask || !brush_alloc(&t, src->w, src->h))
        return 0;
    if (src->pix)
        memcpy(t.pix, src->pix, n);
    memcpy(t.mask, src->mask, n);
    t.hx = src->hx;
    t.hy = src->hy;
    brush_free(dst);
    *dst = t;
    return 1;
}

void brush_build_builtin(void)
{
    int s = g_bsize, x, y;
    double r = s / 2.0, c = (s - 1) / 2.0;

    if (s < 1)
        s = 1;
    brush_free(&g_builtin);
    if (!brush_alloc(&g_builtin, s, s))
        return;
    for (y = 0; y < s; y++)
        for (x = 0; x < s; x++) {
            double dx = x - c, dy = y - c;
            g_builtin.mask[y * s + x] =
                g_bshape == 1 || s <= 2 || dx * dx + dy * dy <= r * r;
        }
    g_builtin.hx = (s - 1) / 2;
    g_builtin.hy = (s - 1) / 2;
}

int brush_from_image(Brush *b, const Image *im, int x, int y, int w, int h,
                     int transp)
{
    Brush t;
    int j, i;

    memset(&t, 0, sizeof t);
    if (w < 1 || h < 1 || !brush_alloc(&t, w, h))
        return 0;
    for (j = 0; j < h; j++)
        for (i = 0; i < w; i++) {
            unsigned char v = im->pix[(long)(y + j) * im->w + x + i];
            t.pix[(long)j * w + i] = v;
            t.mask[(long)j * w + i] = (transp < 0 || v != transp);
        }
    memcpy(t.pal, im->pal, sizeof t.pal);
    t.ncol = im->ncol;
    brush_free(b);
    *b = t;
    return 1;
}

/* Image copy of a brush; transparent pixels get index transp. */
int brush_to_image(const Brush *b, Image *im, int transp)
{
    long i, n = (long)b->w * b->h;

    memset(im, 0, sizeof *im);
    if (!image_alloc(im, b->w, b->h))
        return 0;
    for (i = 0; i < n; i++)
        im->pix[i] = b->mask[i] ? b->pix[i] : (unsigned char)transp;
    memcpy(im->pal, b->pal, sizeof im->pal);
    im->ncol = b->ncol < 2 ? 2 : b->ncol;
    im->transp = transp;
    return 1;
}

static int need_custom(void)
{
    if (!g_use_custom || !g_custom.mask) {
        msg_show("There is no custom brush.|Pick one up with the Brush tool.");
        return 0;
    }
    return 1;
}

/* the current custom brush becomes the base for perspective */
void brush_custom_changed(void)
{
    g_persp_ok = brush_copy(&g_persp_src, &g_custom);
    brush_panel_refresh();
    persp_panel_refresh();
}

void brush_restore_builtin(void)
{
    g_use_custom = 0;
    brush_panel_refresh();
}

void brush_restore_original(void)
{
    if (g_persp_ok && brush_copy(&g_custom, &g_persp_src)) {
        g_use_custom = 1;
        brush_panel_refresh();
    }
}

void picture_to_brush(Doc *d)
{
    if (!brush_from_image(&g_custom, &d->img, 0, 0, d->img.w, d->img.h, g_bg)) {
        msg_show("Not enough memory|for that brush.");
        return;
    }
    g_use_custom = 1;
    g_pick_doc = d;
    g_pick_x = g_pick_y = 0;
    g_pick_w = d->img.w;
    g_pick_h = d->img.h;
    brush_custom_changed();
}

void brush_flip_h(void)
{
    int x, y;
    Brush *b = &g_custom;

    if (!need_custom())
        return;
    for (y = 0; y < b->h; y++) {
        unsigned char *p = b->pix + (long)y * b->w, *m = b->mask + (long)y * b->w;
        for (x = 0; x < b->w / 2; x++) {
            unsigned char t = p[x];
            p[x] = p[b->w - 1 - x];
            p[b->w - 1 - x] = t;
            t = m[x];
            m[x] = m[b->w - 1 - x];
            m[b->w - 1 - x] = t;
        }
    }
    b->hx = b->w - 1 - b->hx;
    brush_custom_changed();
}

void brush_flip_v(void)
{
    int y;
    Brush *b = &g_custom;
    unsigned char *tmp;

    if (!need_custom())
        return;
    tmp = malloc(b->w);
    if (!tmp)
        return;
    for (y = 0; y < b->h / 2; y++) {
        unsigned char *a = b->pix + (long)y * b->w;
        unsigned char *c = b->pix + (long)(b->h - 1 - y) * b->w;
        memcpy(tmp, a, b->w); memcpy(a, c, b->w); memcpy(c, tmp, b->w);
        a = b->mask + (long)y * b->w;
        c = b->mask + (long)(b->h - 1 - y) * b->w;
        memcpy(tmp, a, b->w); memcpy(a, c, b->w); memcpy(c, tmp, b->w);
    }
    free(tmp);
    b->hy = b->h - 1 - b->hy;
    brush_custom_changed();
}

/* clockwise: destination (x,y) comes from source (y, h-1-x) */
void brush_rot90(void)
{
    Brush t, *s = &g_custom;
    int x, y;

    if (!need_custom())
        return;
    t = *s;
    t.pix = t.mask = NULL;
    if (!brush_alloc(&t, s->h, s->w)) {
        msg_show("Not enough memory.");
        return;
    }
    for (y = 0; y < t.h; y++)
        for (x = 0; x < t.w; x++) {
            long k = (long)(s->h - 1 - x) * s->w + y;
            t.pix[(long)y * t.w + x] = s->pix[k];
            t.mask[(long)y * t.w + x] = s->mask[k];
        }
    brush_free(s);
    *s = t;
    brush_custom_changed();
}

void brush_scale(int num, int den)
{
    Brush t, *s = &g_custom;
    int w, h, x, y;

    if (!need_custom())
        return;
    w = (int)((long)s->w * num / den);
    h = (int)((long)s->h * num / den);
    if (w < 1 || h < 1)
        return;
    if (w > MAXDIM || h > MAXDIM) {
        msg_show("The brush would be too large.");
        return;
    }
    t = *s;
    t.pix = t.mask = NULL;
    if (!brush_alloc(&t, w, h)) {
        msg_show("Not enough memory.");
        return;
    }
    for (y = 0; y < h; y++)
        for (x = 0; x < w; x++) {
            long k = (long)(y * den / num) * s->w + (x * den / num);
            t.pix[(long)y * w + x] = s->pix[k];
            t.mask[(long)y * w + x] = s->mask[k];
        }
    brush_free(s);
    *s = t;
    brush_custom_changed();
}

/* ---------- perspective ---------- */

/*
 * Rotate the brush rectangle about its centre (X, then Y, then Z axis),
 * push it away from the eye and project it. q receives the four
 * projected corners: top-left, top-right, bottom-right, bottom-left.
 */
void persp_corners(int w, int h, int ax, int ay, int az, int depth, double *q)
{
    double rx = ax * M_PI / 180.0, ry = ay * M_PI / 180.0, rz = az * M_PI / 180.0;
    double D = depth / 100.0 * (w > h ? w : h);
    double cx[4], cy[4];
    int i;

    if (D < 1.0)
        D = 1.0;
    cx[0] = -w / 2.0; cy[0] = -h / 2.0;
    cx[1] =  w / 2.0; cy[1] = -h / 2.0;
    cx[2] =  w / 2.0; cy[2] =  h / 2.0;
    cx[3] = -w / 2.0; cy[3] =  h / 2.0;
    for (i = 0; i < 4; i++) {
        double x = cx[i], y = cy[i], z = 0.0, t;
        t = y * cos(rx) - z * sin(rx);
        z = y * sin(rx) + z * cos(rx);
        y = t;
        t = x * cos(ry) + z * sin(ry);
        z = -x * sin(ry) + z * cos(ry);
        x = t;
        t = x * cos(rz) - y * sin(rz);
        y = x * sin(rz) + y * cos(rz);
        x = t;
        z += D;
        if (z < D * 0.05)
            z = D * 0.05;
        q[i * 2] = x * D / z;
        q[i * 2 + 1] = y * D / z;
    }
}

/* projective map from the unit square to quad q (Heckbert) */
static int square_to_quad(const double *q, double *m)
{
    double sx = q[0] - q[2] + q[4] - q[6], sy = q[1] - q[3] + q[5] - q[7];
    double g, h;

    if (fabs(sx) < 1e-9 && fabs(sy) < 1e-9) {
        g = h = 0.0;
    } else {
        double dx1 = q[2] - q[4], dx2 = q[6] - q[4];
        double dy1 = q[3] - q[5], dy2 = q[7] - q[5];
        double den = dx1 * dy2 - dx2 * dy1;
        if (fabs(den) < 1e-12)
            return 0;
        g = (sx * dy2 - dx2 * sy) / den;
        h = (dx1 * sy - sx * dy1) / den;
    }
    m[0] = q[2] - q[0] + g * q[2];
    m[1] = q[6] - q[0] + h * q[6];
    m[2] = q[0];
    m[3] = q[3] - q[1] + g * q[3];
    m[4] = q[7] - q[1] + h * q[7];
    m[5] = q[1];
    m[6] = g;
    m[7] = h;
    m[8] = 1.0;
    return 1;
}

int brush_perspective(int ax, int ay, int az, int depth)
{
    Brush *s = &g_persp_src, out;
    double q[8], m[9], inv[9], minx = 1e9, miny = 1e9, maxx = -1e9, maxy = -1e9;
    int w, h, x, y, i;

    if (!g_persp_ok || !s->mask) {
        msg_show("Pick up a brush with the|Brush tool first.");
        return 0;
    }
    persp_corners(s->w, s->h, ax, ay, az, depth, q);
    for (i = 0; i < 4; i++) {
        if (q[i * 2] < minx) minx = q[i * 2];
        if (q[i * 2] > maxx) maxx = q[i * 2];
        if (q[i * 2 + 1] < miny) miny = q[i * 2 + 1];
        if (q[i * 2 + 1] > maxy) maxy = q[i * 2 + 1];
    }
    w = (int)ceil(maxx - minx);
    h = (int)ceil(maxy - miny);
    if (w < 1) w = 1;
    if (h < 1) h = 1;
    if (w > MAXDIM || h > MAXDIM) {
        msg_show("The brush would be too large.|Increase the depth.");
        return 0;
    }
    for (i = 0; i < 4; i++) {
        q[i * 2] -= minx;
        q[i * 2 + 1] -= miny;
    }
    if (!square_to_quad(q, m)) {
        msg_show("The brush is seen edge-on.");
        return 0;
    }
    /* inverse via the adjugate (scale does not matter projectively) */
    inv[0] = m[4] * m[8] - m[5] * m[7];
    inv[1] = m[2] * m[7] - m[1] * m[8];
    inv[2] = m[1] * m[5] - m[2] * m[4];
    inv[3] = m[5] * m[6] - m[3] * m[8];
    inv[4] = m[0] * m[8] - m[2] * m[6];
    inv[5] = m[2] * m[3] - m[0] * m[5];
    inv[6] = m[3] * m[7] - m[4] * m[6];
    inv[7] = m[1] * m[6] - m[0] * m[7];
    inv[8] = m[0] * m[4] - m[1] * m[3];

    memset(&out, 0, sizeof out);
    if (!brush_alloc(&out, w, h)) {
        msg_show("Not enough memory.");
        return 0;
    }
    memcpy(out.pal, s->pal, sizeof out.pal);
    out.ncol = s->ncol;

    progress_begin("Perspective...");
    for (y = 0; y < h; y++) {
        double py = y + 0.5, px = 0.5;
        double nu = inv[0] * px + inv[1] * py + inv[2];
        double nv = inv[3] * px + inv[4] * py + inv[5];
        double dn = inv[6] * px + inv[7] * py + inv[8];
        for (x = 0; x < w; x++, nu += inv[0], nv += inv[3], dn += inv[6]) {
            double u, v;
            long k;
            if (fabs(dn) < 1e-12)
                continue;
            u = nu / dn;
            v = nv / dn;
            if (u < 0.0 || u >= 1.0 || v < 0.0 || v >= 1.0)
                continue;
            k = (long)(v * s->h) * s->w + (long)(u * s->w);
            if (!s->mask[k])
                continue;
            out.pix[(long)y * w + x] = s->pix[k];
            out.mask[(long)y * w + x] = 1;
        }
        if (!progress(y, h)) {
            progress_end();
            brush_free(&out);
            return 0;
        }
    }
    progress_end();
    brush_free(&g_custom);
    g_custom = out;
    g_use_custom = 1;
    brush_panel_refresh();
    return 1;
}
