/*
 * Copyright (c) 2026 Frank Bullen
 * SPDX-License-Identifier: MIT
 * See LICENSE for the full licence text.
 */
/*
 * FPaint - display layer.
 *
 * Converts colour-index pictures into whatever the screen uses:
 *   PF_PLANAR  1..8 bitplanes (ST, TT, Falcon), via VDI standard format
 *              and vr_trnfm, so interleaved and non-interleaved both work
 *   PF_PACKED  8-bit chunky graphics cards (EdDI)
 *   PF_TRUE    15/16/24/32-bit, pixel layout from vq_scrninfo (EdDI),
 *              otherwise chosen by the number of planes (see setup_true)
 * Monochrome is ordered-dithered. Palette switching is done with vs_color.
 */
#include "fpaint.h"
#include <mint/cookie.h>

short g_planes, g_npens;
int g_pixfmt, g_eddi;
short g_pen2hw[256];
RGB g_syspal[256], g_loaded[256];
Doc *g_paldoc;
short g_ui[4];

static short sysvdi[256][3];
static unsigned char pen_changed[256];
static unsigned long rtab[256], gtab[256], btab[256];
static int bytespp = 1, intel_order;
static short bg_hw, white_hw, black_hw;
static unsigned long bg_px;
static unsigned char *rbuf, *tbuf;
static long rbuf_sz;
static short linebuf[MAXDIM + 32];
static unsigned char hwbuf[MAXDIM + 32];
static unsigned long spread[16];   /* plane bits of a nibble, one per byte */

static const unsigned char bayer[4][4] = {
    { 0, 8, 2, 10 }, { 12, 4, 14, 6 }, { 3, 11, 1, 9 }, { 15, 7, 13, 5 }
};

int screen_has_clut(void)
{
    return g_planes > 1 && g_planes <= 8;
}

int nearest(const RGB *pal, int n, int r, int g, int b)
{
    long best = 0x7fffffffL, dist;
    int i, bi = 0, dr, dg, db;

    for (i = 0; i < n; i++) {
        dr = pal[i].r - r;
        dg = pal[i].g - g;
        db = pal[i].b - b;
        dist = (long)dr * dr * 3 + (long)dg * dg * 4 + (long)db * db * 2;
        if (dist < best) {
            best = dist;
            bi = i;
            if (!dist)
                break;
        }
    }
    return bi;
}

unsigned long screen_truepixel(int r, int g, int b)
{
    return rtab[r & 255] | gtab[g & 255] | btab[b & 255];
}

static void put_px(unsigned char *p, unsigned long v)
{
    switch (bytespp) {
    case 2:
        if (intel_order) { p[0] = v; p[1] = v >> 8; }
        else { p[0] = v >> 8; p[1] = v; }
        break;
    case 3:
        if (intel_order) { p[0] = v; p[1] = v >> 8; p[2] = v >> 16; }
        else { p[0] = v >> 16; p[1] = v >> 8; p[2] = v; }
        break;
    case 4:
        if (intel_order) { p[0] = v; p[1] = v >> 8; p[2] = v >> 16; p[3] = v >> 24; }
        else { p[0] = v >> 24; p[1] = v >> 16; p[2] = v >> 8; p[3] = v; }
        break;
    default:
        p[0] = v;
    }
}

/* bits[k] = pixel bit used for bit k (LSB first) of a colour component */
static void build_tab(unsigned long *tab, const short *bits, int nbits)
{
    int v, k;
    long cv;
    unsigned long px;

    if (nbits <= 0)
        nbits = 0;
    for (v = 0; v < 256; v++) {
        px = 0;
        cv = nbits ? (long)v * ((1L << nbits) - 1) / 255 : 0;
        for (k = 0; k < nbits && k < 16; k++)
            if ((cv & (1L << k)) && bits[k] >= 0)
                px |= 1UL << bits[k];
        tab[v] = px;
    }
}

static void setup_true(const short *si)
{
    bytespp = (g_planes + 7) / 8;
    if (g_eddi && si[0] == 2 && si[8] > 0) {
        build_tab(rtab, si + 16, si[8]);
        build_tab(gtab, si + 32, si[9]);
        build_tab(btab, si + 48, si[10]);
        intel_order = (si[14] & 0x80) != 0;
    }
    else
    {
        /*
         * No EdDI: go by the number of planes, never "more than 8 means 16".
         *   15  0RRRRRGG GGGBBBBB
         *   16  RRRRRGGG GG0BBBBB  (the Falcon's; SpriNTtoMac uses it too)
         *   24  bytes RR GG BB
         *   32  a long 0x00RRGGBB, bytes 00 RR GG BB
         * One pixel after another, nothing interleaved, high byte first.
         */
        static const short r15[5] = { 10, 11, 12, 13, 14 };
        static const short g15[5] = { 5, 6, 7, 8, 9 };
        static const short r16[5] = { 11, 12, 13, 14, 15 };
        static const short g16[5] = { 6, 7, 8, 9, 10 };
        static const short b5[5] = { 0, 1, 2, 3, 4 };
        static const short r8[8] = { 16, 17, 18, 19, 20, 21, 22, 23 };
        static const short g8[8] = { 8, 9, 10, 11, 12, 13, 14, 15 };
        static const short b8[8] = { 0, 1, 2, 3, 4, 5, 6, 7 };

        intel_order = 0;
        if (g_planes <= 16)
        {
            build_tab(rtab, g_planes == 15 ? r15 : r16, 5);
            build_tab(gtab, g_planes == 15 ? g15 : g16, 5);
            build_tab(btab, b5, 5);
            bytespp = 2;
        }
        else
        {
            build_tab(rtab, r8, 8);
            build_tab(gtab, g8, 8);
            build_tab(btab, b8, 8);
            bytespp = g_planes == 24 ? 3 : 4;
        }
    }
}

/* Find which hardware pixel value each VDI pen produces (plain TOS). */
static void probe_pens(void)
{
    MFDB scr, sav;
    short buf[16], pxy[8], pel, idx, i;

    memset(&scr, 0, sizeof scr);
    memset(&sav, 0, sizeof sav);
    sav.fd_addr = buf;
    sav.fd_w = 16;
    sav.fd_h = 1;
    sav.fd_wdwidth = 1;
    sav.fd_nplanes = g_planes;

    wind_update(BEG_UPDATE);
    graf_mouse(M_OFF, NULL);
    pxy[0] = pxy[1] = pxy[2] = pxy[3] = 0;
    pxy[4] = pxy[5] = pxy[6] = pxy[7] = 0;
    vro_cpyfm(g_vh, S_ONLY, pxy, &scr, &sav);
    vs_clip(g_vh, 0, pxy);
    vswr_mode(g_vh, MD_REPLACE);
    vsf_interior(g_vh, FIS_SOLID);
    vsf_perimeter(g_vh, 0);
    for (i = 0; i < g_npens; i++) {
        short r[4] = { 0, 0, 0, 0 };
        vsf_color(g_vh, i);
        vr_recfl(g_vh, r);
        v_get_pixel(g_vh, 0, 0, &pel, &idx);
        g_pen2hw[i] = pel;
    }
    vro_cpyfm(g_vh, S_ONLY, pxy, &sav, &scr);
    graf_mouse(M_ON, NULL);
    wind_update(END_UPDATE);
}

void screen_update_ui(void)
{
    g_ui[UI_WHITE] = nearest(g_loaded, g_npens, 255, 255, 255);
    g_ui[UI_BLACK] = nearest(g_loaded, g_npens, 0, 0, 0);
    g_ui[UI_LGREY] = nearest(g_loaded, g_npens, 192, 192, 192);
    g_ui[UI_DGREY] = nearest(g_loaded, g_npens, 96, 96, 96);
    white_hw = g_pen2hw[g_ui[UI_WHITE]];
    black_hw = g_pen2hw[g_ui[UI_BLACK]];
    bg_hw = g_pen2hw[g_ui[UI_DGREY]];
    bg_px = screen_truepixel(96, 96, 104);
}

void screen_init(void)
{
    short ext[57], si[272], i;
    long val = 0;

    vq_extnd(g_vh, 1, ext);
    g_planes = ext[4];
    g_npens = g_planes <= 8 ? (1 << g_planes) : 256;
    g_eddi = (Getcookie(0x45644449L, &val) == C_FOUND);
    memset(si, 0, sizeof si);
    if (g_eddi)
        vq_scrninfo(g_vh, si);
    for (i = 0; i < 256; i++)
        g_pen2hw[i] = i;
    for (i = 0; i < 16; i++)
        spread[i] = (unsigned long)(i & 1) | ((unsigned long)((i >> 1) & 1) << 8) |
                    ((unsigned long)((i >> 2) & 1) << 16) | ((unsigned long)((i >> 3) & 1) << 24);

    if (g_planes > 8) {
        g_pixfmt = PF_TRUE;
        setup_true(si);
    } else if (g_eddi && si[0] == 2 && g_planes == 8) {
        g_pixfmt = PF_PACKED;
        bytespp = 1;
        for (i = 0; i < 256; i++)
            g_pen2hw[i] = si[16 + i];
    } else {
        g_pixfmt = PF_PLANAR;
        if (g_eddi && si[1] == 1)
            for (i = 0; i < g_npens; i++)
                g_pen2hw[i] = si[16 + i];
        else if (g_planes > 1)
            probe_pens();
    }

    for (i = 0; i < g_npens; i++) {
        vq_color(g_vh, i, 1, sysvdi[i]);
        g_syspal[i].r = (unsigned char)((long)sysvdi[i][0] * 255 / 1000);
        g_syspal[i].g = (unsigned char)((long)sysvdi[i][1] * 255 / 1000);
        g_syspal[i].b = (unsigned char)((long)sysvdi[i][2] * 255 / 1000);
    }
    memcpy(g_loaded, g_syspal, sizeof(RGB) * 256);
    screen_update_ui();
}

void screen_map_pal(const RGB *pal, int n, ColourMap *m, int direct)
{
    int i, pen;

    for (i = 0; i < n; i++) {
        const RGB *c = &pal[i];
        m->lum[i] = (unsigned char)((c->r * 77 + c->g * 151 + c->b * 28) >> 8);
        if (g_pixfmt == PF_TRUE) {
            m->px[i] = screen_truepixel(c->r, c->g, c->b);
        } else {
            pen = direct ? i : nearest(g_loaded, g_npens, c->r, c->g, c->b);
            m->hw[i] = g_pen2hw[pen];
        }
    }
}

void screen_map_doc(Doc *d)
{
    screen_map_pal(d->img.pal, d->img.ncol, &d->map,
                   d == g_paldoc && screen_has_clut() &&
                   d->img.ncol <= g_npens);
}

void screen_remap_all(void)
{
    Doc *d;

    for (d = g_docs; d; d = d->next)
        screen_map_doc(d);
}

/* Reduce a picture's palette to the number of hardware pens. */
static void make_dispal(Doc *d)
{
    unsigned long *cnt;
    long i, n = (long)d->img.w * d->img.h;
    int got;

    if (d->dispal_ok)
        return;
    cnt = calloc(256, sizeof(unsigned long));
    if (!cnt) {
        memcpy(d->dispal, d->img.pal, sizeof(RGB) * g_npens);
        d->dispal_ok = 1;
        return;
    }
    for (i = 0; i < n; i++)
        cnt[d->img.pix[i]]++;
    got = mc_quantise(d->img.pal, cnt, d->img.ncol, d->dispal, g_npens);
    while (got < g_npens) {
        d->dispal[got] = g_syspal[got];
        got++;
    }
    free(cnt);
    d->dispal_ok = 1;
}

void screen_set_pen(int pen, RGB c)
{
    short rgb[3];

    if (!screen_has_clut() || pen < 0 || pen >= g_npens)
        return;
    rgb[0] = (short)((long)c.r * 1000 / 255);
    rgb[1] = (short)((long)c.g * 1000 / 255);
    rgb[2] = (short)((long)c.b * 1000 / 255);
    vs_color(g_vh, pen, rgb);
    g_loaded[pen] = c;
    pen_changed[pen] = 1;
}

/* Load d's palette into the hardware pens, or the system one for NULL. */
void screen_set_palette(Doc *d, int force)
{
    RGB target[256];
    int i, n = g_npens;

    if (!screen_has_clut()) {
        g_paldoc = d;
        return;
    }
    if (d == g_paldoc && !force)
        return;
    memcpy(target, g_syspal, sizeof(RGB) * n);
    if (d) {
        if (d->img.ncol <= n) {
            memcpy(target, d->img.pal, sizeof(RGB) * d->img.ncol);
        } else {
            make_dispal(d);
            memcpy(target, d->dispal, sizeof(RGB) * n);
        }
    }
    for (i = 0; i < n; i++) {
        if (!d) {
            if (pen_changed[i] || force) {
                vs_color(g_vh, i, sysvdi[i]);
                pen_changed[i] = 0;
            }
        } else if (force || memcmp(&target[i], &g_loaded[i], sizeof(RGB))) {
            screen_set_pen(i, target[i]);
        }
    }
    memcpy(g_loaded, target, sizeof(RGB) * n);
    g_paldoc = d;
    screen_update_ui();
}

static int ensure_bufs(long n)
{
    if (n <= rbuf_sz)
        return 1;
    free(rbuf);
    free(tbuf);
    rbuf = malloc(n);
    tbuf = malloc(n);
    if (!rbuf || !tbuf) {
        free(rbuf);
        free(tbuf);
        rbuf = tbuf = NULL;
        rbuf_sz = 0;
        return 0;
    }
    rbuf_sz = n;
    return 1;
}

#define BAND_BYTES 32000L

/*
 * Draw a w*h block at screen x,y. f() supplies colour indices per row
 * (-1 = backdrop). The caller has already clipped the rectangle.
 */
void screen_blit(int x, int y, int w, int h, const ColourMap *m,
                 FetchFn f, void *ctx)
{
    int W16, band, y0, nb, r, i, p, planes = g_planes;
    long rowbytes;
    MFDB src, dev, scr;
    short pxy[8];

    if (w <= 0 || h <= 0 || w > MAXDIM)
        return;
    W16 = (w + 15) & ~15;
    if (g_pixfmt == PF_PLANAR)
        rowbytes = (long)(W16 / 8) * planes;
    else
        rowbytes = (long)W16 * bytespp;
    band = (int)(BAND_BYTES / rowbytes);
    if (band < 1)
        band = 1;
    if (band > h)
        band = h;
    if (!ensure_bufs(rowbytes * band)) {
        band = 1;
        if (!ensure_bufs(rowbytes))
            return;
    }
    memset(&scr, 0, sizeof scr);

    for (y0 = 0; y0 < h; y0 += band) {
        nb = h - y0 < band ? h - y0 : band;
        for (r = 0; r < nb; r++) {
            int sy = y + y0 + r;
            f(ctx, sy, x, w, linebuf);
            if (g_pixfmt == PF_PLANAR) {
                /*
                 * Chunky to planar, 8 pixels at a time: spread[] turns a
                 * nibble into one bit per byte, so after shifting by the
                 * pixel position byte p of the sum is plane p's byte.
                 */
                long pb = (long)(W16 / 8) * nb;   /* bytes per plane */
                unsigned char *rowp = rbuf + (long)r * (W16 / 8);
                int k, j;
                if (planes == 1) {
                    const unsigned char *bay = bayer[sy & 3];
                    for (i = 0; i < w; i++) {
                        short v = linebuf[i];
                        int lum = v < 0 ? 128 : m->lum[v];
                        hwbuf[i] = (unsigned char)(lum < bay[(x + i) & 3] * 16 + 8 ? black_hw : white_hw);
                    }
                } else {
                    unsigned char bg = (unsigned char)bg_hw;
                    for (i = 0; i < w; i++)
                        hwbuf[i] = linebuf[i] < 0 ? bg : (unsigned char)m->hw[linebuf[i]];
                }
                for (i = w; i < W16; i++)
                    hwbuf[i] = 0;
                for (k = 0; k < W16 / 8; k++) {
                    const unsigned char *h8 = hwbuf + k * 8;
                    unsigned long lo = 0, hi = 0;
                    for (j = 0; j < 8; j++)
                        lo |= spread[h8[j] & 15] << (7 - j);
                    if (planes > 4)
                        for (j = 0; j < 8; j++)
                            hi |= spread[h8[j] >> 4] << (7 - j);
                    for (p = 0; p < planes && p < 4; p++)
                        rowp[p * pb + k] = (unsigned char)(lo >> (8 * p));
                    for (p = 4; p < planes; p++)
                        rowp[p * pb + k] = (unsigned char)(hi >> (8 * (p - 4)));
                }
            } else if (g_pixfmt == PF_PACKED) {
                unsigned char *d = rbuf + (long)r * rowbytes;
                for (i = 0; i < w; i++)
                    d[i] = (unsigned char)(linebuf[i] < 0 ? bg_hw : m->hw[linebuf[i]]);
            } else {
                unsigned char *d = rbuf + (long)r * rowbytes;
                for (i = 0; i < w; i++, d += bytespp)
                    put_px(d, linebuf[i] < 0 ? bg_px : m->px[linebuf[i]]);
            }
        }
        memset(&src, 0, sizeof src);
        src.fd_addr = rbuf;
        src.fd_w = W16;
        src.fd_h = nb;
        src.fd_wdwidth = W16 / 16;
        src.fd_nplanes = planes;
        if (g_pixfmt == PF_PLANAR) {
            src.fd_stand = 1;
            dev = src;
            dev.fd_addr = tbuf;
            dev.fd_stand = 0;
            vr_trnfm(g_vh, &src, &dev);
        } else {
            src.fd_stand = 0;
            dev = src;
        }
        pxy[0] = 0; pxy[1] = 0; pxy[2] = w - 1; pxy[3] = nb - 1;
        pxy[4] = x; pxy[5] = y + y0; pxy[6] = x + w - 1; pxy[7] = y + y0 + nb - 1;
        vro_cpyfm(g_vh, S_ONLY, pxy, &dev, &scr);
    }
}

void screen_blit_clip(const GRECT *clip, int x, int y, int w, int h,
                      const ColourMap *m, FetchFn f, void *ctx)
{
    GRECT a;

    a.g_x = x; a.g_y = y; a.g_w = w; a.g_h = h;
    if (!rc_intersect(clip, &a))
        return;
    screen_blit(a.g_x, a.g_y, a.g_w, a.g_h, m, f, ctx);
}

/*
 * Turn a device-format bitmap into a 0/1 mask: a pixel is "ink" when it
 * differs from the background pixel found in column bgx of the same row.
 */
int screen_mfdb_mask(MFDB *m, int w, int h, unsigned char *mask, int bgx)
{
    int x, y, p, planes = m->fd_nplanes;
    long wpl = m->fd_wdwidth;

    if (planes <= 8 && (planes == 1 || g_pixfmt == PF_PLANAR)) {
        long sz = wpl * 2L * m->fd_h * planes, plane = wpl * m->fd_h;
        unsigned short *buf = malloc(sz);
        if (!buf)
            return 0;
        if (planes > 1) {
            MFDB s = *m, d = *m;
            s.fd_stand = 0;
            d.fd_addr = buf;
            d.fd_stand = 1;
            vr_trnfm(g_vh, &s, &d);
        } else
            memcpy(buf, m->fd_addr, sz);
        for (y = 0; y < h; y++) {
            unsigned short *row = buf + (long)y * wpl;
            int bg = 0;
            for (p = 0; p < planes; p++)
                if (row[p * plane + (bgx >> 4)] & (0x8000U >> (bgx & 15)))
                    bg |= 1 << p;
            for (x = 0; x < w; x++) {
                int v = 0;
                for (p = 0; p < planes; p++)
                    if (row[p * plane + (x >> 4)] & (0x8000U >> (x & 15)))
                        v |= 1 << p;
                mask[(long)y * w + x] = (v != bg);
            }
        }
        free(buf);
    } else {
        int bpp = (planes + 7) / 8;
        long rowb = wpl * 2L * planes;
        unsigned char *base = m->fd_addr;
        for (y = 0; y < h; y++) {
            unsigned char *row = base + (long)y * rowb;
            unsigned char *bgp = row + (long)bgx * bpp;
            for (x = 0; x < w; x++)
                mask[(long)y * w + x] = memcmp(row + (long)x * bpp, bgp, bpp) != 0;
        }
    }
    return 1;
}
