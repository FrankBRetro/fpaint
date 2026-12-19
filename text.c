/*
 * Copyright (c) 2026 Frank Bullen
 * SPDX-License-Identifier: MIT
 * See LICENSE for the full licence text.
 */
/*
 * FPaint - GDOS support: font list, text rendering into a brush mask,
 * and printing through the GDOS printer driver (device 21).
 */
#include "fpaint.h"
#include <unistd.h>

int g_gdos, g_nfonts, g_font_sel, g_font_top, g_font_size = 10, g_text_dirty = 1;
FontInfo g_fonts[MAXFONTS];
char g_text[80] = "FPaint";

static Brush textb;
static int fonts_loaded;

/* Only checks for GDOS: loading the fonts can take seconds with many
   (or scalable) fonts, so it is put off until text is first needed. */
void gdos_init(void)
{
    g_gdos = vq_gdos() != GDOS_NONE;
    g_fonts[0].id = 1;
    strcpy(g_fonts[0].name, "System");
    g_nfonts = 1;
}

void fonts_ensure(void)
{
    int i, n;
    char name[40];

    if (!g_gdos || fonts_loaded)
        return;
    fonts_loaded = 1;
    g_busy++;
    mouse_sync();
    n = vst_load_fonts(g_vh_text, 0);
    g_nfonts = 0;
    for (i = 1; i <= n + 1 && g_nfonts < MAXFONTS; i++) {
        memset(name, 0, sizeof name);
        g_fonts[g_nfonts].id = vqt_name(g_vh_text, i, name);
        name[32] = 0;
        strcpy(g_fonts[g_nfonts].name, name[0] ? name : "System");
        g_nfonts++;
    }
    if (!g_nfonts) {
        g_fonts[0].id = 1;
        strcpy(g_fonts[0].name, "System");
        g_nfonts = 1;
    }
    g_busy--;
    mouse_sync();
}

void gdos_exit(void)
{
    if (fonts_loaded)
        vst_unload_fonts(g_vh_text, 0);
    brush_free(&textb);
}

static void set_font(short h)
{
    short d;

    vst_font(h, g_fonts[g_font_sel].id);
    vst_point(h, g_font_size, &d, &d, &d, &d);
    vst_effects(h, 0);
    vst_rotation(h, 0);
    vst_alignment(h, 0, 5, &d, &d);
}

static void text_extent(short h, int *w, int *ht)
{
    short ext[8];
    int i, minx = 32767, maxx = -32767, miny = 32767, maxy = -32767;

    vqt_extent(h, g_text, ext);
    for (i = 0; i < 4; i++) {
        if (ext[i * 2] < minx) minx = ext[i * 2];
        if (ext[i * 2] > maxx) maxx = ext[i * 2];
        if (ext[i * 2 + 1] < miny) miny = ext[i * 2 + 1];
        if (ext[i * 2 + 1] > maxy) maxy = ext[i * 2 + 1];
    }
    *w = maxx - minx + 2;
    *ht = maxy - miny + 1;
}

/* Render through an EdDI off-screen bitmap: never touches the screen. */
static int render_offscreen(int w, int h, unsigned char *mask)
{
    short wi[20], wo[57], bh, r[4], i;
    MFDB bm;
    int ok = 0, try_planes;

    for (try_planes = 1; try_planes >= 0 && !ok; try_planes--) {
        memset(&bm, 0, sizeof bm);
        bm.fd_w = (w + 2 + 15) & ~15;
        bm.fd_h = h;
        bm.fd_wdwidth = bm.fd_w / 16;
        bm.fd_nplanes = try_planes;        /* 1 = mono, 0 = screen format */
        for (i = 0; i < 20; i++)
            wi[i] = 0;
        for (i = 0; i < 10; i++)
            wi[i] = 1;
        wi[10] = 2;
        wi[11] = bm.fd_w - 1;
        wi[12] = h - 1;
        wi[13] = 278;
        wi[14] = 278;
        bh = g_phys;
        v_opnbm(wi, &bm, &bh, wo);
        if (bh <= 0)
            continue;
        if (g_gdos)
            vst_load_fonts(bh, 0);
        vswr_mode(bh, MD_REPLACE);
        vsf_interior(bh, FIS_SOLID);
        vsf_color(bh, 0);
        vsf_perimeter(bh, 0);
        r[0] = 0; r[1] = 0; r[2] = bm.fd_w - 1; r[3] = h - 1;
        vr_recfl(bh, r);
        set_font(bh);
        vswr_mode(bh, MD_TRANS);
        vst_color(bh, 1);
        v_gtext(bh, 0, 0, g_text);
        ok = screen_mfdb_mask(&bm, w, h, mask, bm.fd_w - 1);
        if (g_gdos)
            vst_unload_fonts(bh, 0);
        v_clsbm(bh);
    }
    return ok;
}

/*
 * Plain TOS fallback: draw the text into the (topped, locked) paint window,
 * read it back and restore what was there.
 */
static int render_onscreen(Doc *d, int w, int h, unsigned char *mask)
{
    GRECT wk;
    MFDB scr, sav, cap;
    short pxy[8], r[4];
    int rw = (w + 2 + 15) & ~15, ok;
    long sz;

    doc_get_work(d, &wk);
    rc_intersect(&g_desk, &wk);
    if (rw > wk.g_w)
        rw = wk.g_w;
    if (rw < w + 2 || h > wk.g_h)
        return -1;
    memset(&scr, 0, sizeof scr);
    memset(&sav, 0, sizeof sav);
    sav.fd_w = (rw + 15) & ~15;
    sav.fd_h = h;
    sav.fd_wdwidth = sav.fd_w / 16;
    sav.fd_nplanes = g_planes;
    sz = (long)sav.fd_wdwidth * 2 * h * g_planes;
    sav.fd_addr = malloc(sz);
    cap = sav;
    cap.fd_addr = malloc(sz);
    if (!sav.fd_addr || !cap.fd_addr) {
        free(sav.fd_addr);
        free(cap.fd_addr);
        return 0;
    }
    graf_mouse(M_OFF, NULL);
    pxy[0] = wk.g_x; pxy[1] = wk.g_y; pxy[2] = wk.g_x + rw - 1; pxy[3] = wk.g_y + h - 1;
    pxy[4] = 0; pxy[5] = 0; pxy[6] = rw - 1; pxy[7] = h - 1;
    vro_cpyfm(g_vh, S_ONLY, pxy, &scr, &sav);

    r[0] = wk.g_x; r[1] = wk.g_y; r[2] = wk.g_x + rw - 1; r[3] = wk.g_y + h - 1;
    vs_clip(g_vh_text, 1, r);
    vswr_mode(g_vh_text, MD_REPLACE);
    vsf_interior(g_vh_text, FIS_SOLID);
    vsf_perimeter(g_vh_text, 0);
    vsf_color(g_vh_text, 0);
    vr_recfl(g_vh_text, r);
    set_font(g_vh_text);
    vswr_mode(g_vh_text, MD_TRANS);
    vst_color(g_vh_text, 1);
    v_gtext(g_vh_text, wk.g_x, wk.g_y, g_text);
    vs_clip(g_vh_text, 0, r);

    vro_cpyfm(g_vh, S_ONLY, pxy, &scr, &cap);
    pxy[0] = 0; pxy[1] = 0; pxy[2] = rw - 1; pxy[3] = h - 1;
    pxy[4] = wk.g_x; pxy[5] = wk.g_y; pxy[6] = wk.g_x + rw - 1; pxy[7] = wk.g_y + h - 1;
    vro_cpyfm(g_vh, S_ONLY, pxy, &sav, &scr);
    graf_mouse(M_ON, NULL);

    ok = screen_mfdb_mask(&cap, w, h, mask, rw - 1);
    free(sav.fd_addr);
    free(cap.fd_addr);
    return ok;
}

/* Called from the text tool with the screen locked. */
Brush *text_brush(Doc *d)
{
    int w, h, r;
    Brush t;

    fonts_ensure();
    if (!g_text[0]) {
        msg_show("Type some text into the|Text window first.");
        return NULL;
    }
    if (!g_text_dirty && textb.mask)
        return &textb;
    set_font(g_vh_text);
    text_extent(g_vh_text, &w, &h);
    if (w < 1 || h < 1 || w > MAXDIM || h > MAXDIM)
        return NULL;
    memset(&t, 0, sizeof t);
    if (!brush_alloc(&t, w, h)) {
        msg_show("Not enough memory for the text.");
        return NULL;
    }
    r = 0;
    if (g_eddi)
        r = render_offscreen(w, h, t.mask);
    if (!r)
        r = render_onscreen(d, w, h, t.mask);
    if (r <= 0) {
        brush_free(&t);
        if (r < 0)
            msg_show("The text is bigger than the|window. Enlarge the window|or use a smaller size.");
        return NULL;
    }
    t.hx = t.hy = 0;
    brush_free(&textb);
    textb = t;
    g_text_dirty = 0;
    return &textb;
}

/* ---------- printing ---------- */

static const unsigned char bayer8[8][8] = {
    {  0, 32,  8, 40,  2, 34, 10, 42 }, { 48, 16, 56, 24, 50, 18, 58, 26 },
    { 12, 44,  4, 36, 14, 46,  6, 38 }, { 60, 28, 52, 20, 62, 30, 54, 22 },
    {  3, 35, 11, 43,  1, 33,  9, 41 }, { 51, 19, 59, 27, 49, 17, 57, 25 },
    { 15, 47,  7, 39, 13, 45,  5, 37 }, { 63, 31, 55, 23, 61, 29, 53, 21 }
};

void print_doc(Doc *d)
{
    short wi[11], wo[57], ph, pxy[4], i;
    Image m;
    unsigned char lum[256];
    char path[256], err[128];
    long x, y;

    if (!g_gdos) {
        msg_show("Printing needs GDOS (or NVDI)|with a printer driver.");
        return;
    }
    for (i = 0; i < 10; i++)
        wi[i] = 1;
    wi[0] = 21;
    wi[10] = 2;
    v_opnwk(wi, &ph, wo);
    if (ph <= 0) {
        msg_show("No printer driver found.|Check device 21 in ASSIGN.SYS.");
        return;
    }
    memset(&m, 0, sizeof m);
    if (!image_alloc(&m, d->img.w, d->img.h)) {
        v_clswk(ph);
        msg_show("Not enough memory to print.");
        return;
    }
    m.ncol = 2;
    m.pal[0].r = m.pal[0].g = m.pal[0].b = 255;     /* 0 white, 1 ink */
    for (i = 0; i < d->img.ncol; i++) {
        RGB c = d->img.pal[i];
        lum[i] = (unsigned char)((c.r * 77 + c.g * 151 + c.b * 28) >> 8);
    }
    progress_begin("Printing...");
    for (y = 0; y < d->img.h; y++) {
        unsigned char *s = d->img.pix + y * d->img.w, *o = m.pix + y * d->img.w;
        for (x = 0; x < d->img.w; x++)
            o[x] = lum[s[x]] < bayer8[y & 7][x & 7] * 4 + 2;
        if (!progress(y, d->img.h * 2L))
            break;
    }
    clip_dir(path);
    strcat(path, "FPPRINT.IMG");
    if (y == d->img.h && img_save(path, &m, err)) {
        pxy[0] = 0;
        pxy[1] = 0;
        pxy[2] = wo[0];
        pxy[3] = wo[1];
        v_bit_image(ph, path, 1, 0, 0, 1, 1, pxy);
        v_updwk(ph);
    } else if (y == d->img.h)
        msg_show("Could not write the print file:|%s", err);
    progress_end();
    v_clswk(ph);
    unlink(path);
    image_free(&m);
}
