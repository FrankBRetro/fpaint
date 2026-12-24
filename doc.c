/*
 * Copyright (c) 2026 Frank Bullen
 * SPDX-License-Identifier: MIT
 * See LICENSE for the full licence text.
 */
/*
 * FPaint - picture documents and their windows (scrolling, magnification,
 * redraw, undo, iconify).
 */
#include "fpaint.h"

static int cascade;

int image_alloc(Image *im, int w, int h)
{
    im->w = w;
    im->h = h;
    im->pix = malloc((long)w * h);
    if (!im->pix)
        return 0;
    memset(im->pix, 0, (long)w * h);
    im->transp = -1;
    return 1;
}

void image_free(Image *im)
{
    free(im->pix);
    im->pix = NULL;
}

/*
 * New pictures start with the system (VDI) palette, so they look right
 * without touching the hardware palette. Colours beyond the screen's
 * pens are filled in with a colour cube and grey ramp.
 */
void image_default_palette(Image *im, int n)
{
    int i, k, sys = g_npens < n ? g_npens : n;

    im->ncol = n;
    for (i = 0; i < sys; i++)
        im->pal[i] = g_syspal[i];
    for (i = sys; i < n; i++) {
        k = n - sys > 1 ? (int)((long)(i - sys) * 239 / (n - sys - 1)) : 0;
        if (k < 216) {
            im->pal[i].r = (k / 36) * 51;
            im->pal[i].g = ((k / 6) % 6) * 51;
            im->pal[i].b = (k % 6) * 51;
        } else
            im->pal[i].r = im->pal[i].g = im->pal[i].b =
                (unsigned char)(8 + (k - 216) * 10);
    }
}

Doc *doc_from_win(short w)
{
    Doc *d;

    if (w <= 0)
        return NULL;
    for (d = g_docs; d; d = d->next)
        if (d->win == w)
            return d;
    return NULL;
}

int doc_valid(Doc *x)
{
    Doc *d;

    for (d = g_docs; d; d = d->next)
        if (d == x)
            return 1;
    return 0;
}

Doc *doc_create(Image *im)
{
    Doc *d = calloc(1, sizeof(Doc));

    if (!d)
        return NULL;
    d->img = *im;
    if (d->img.ncol < 2) {
        d->img.ncol = 2;
    }
    d->zoom = 1;
    d->win = -1;
    d->dx0 = 1;
    d->dx1 = 0;
    d->next = g_docs;
    g_docs = d;
    screen_map_doc(d);
    return d;
}

Doc *doc_new(int w, int h, int ncol)
{
    Image im;
    Doc *d;

    memset(&im, 0, sizeof im);
    if (!image_alloc(&im, w, h)) {
        msg_show("Not enough memory for a|%d x %d picture.", w, h);
        return NULL;
    }
    image_default_palette(&im, ncol);
    d = doc_create(&im);
    if (!d) {
        image_free(&im);
        return NULL;
    }
    if (!doc_open_window(d)) {
        doc_destroy(d);
        return NULL;
    }
    if (g_fg >= ncol) g_fg = 1;
    if (g_bg >= ncol) g_bg = 0;
    return d;
}

void doc_get_work(Doc *d, GRECT *r)
{
    wind_get_grect(d->win, WF_WORKXYWH, r);
}

const char *path_base(const char *p)
{
    const char *s = strrchr(p, '\\');
    const char *t = strrchr(p, '/');

    if (t > s)
        s = t;
    return s ? s + 1 : p;
}

void doc_settitle(Doc *d)
{
    char sn[64];

    /* a long name is shortened so it fits title[96] */
    sprintf(d->title, " %s%s ", d->dirty ? "*" : "",
            d->path[0] ? name_short(d->path, sn, 60) : "Untitled");
    if (d->win > 0)
        wind_set_str(d->win, WF_NAME, d->title);
}

void doc_set_dirty(Doc *d, int f)
{
    if (d->dirty != f) {
        d->dirty = f;
        doc_settitle(d);
    }
}

void doc_info_text(Doc *d, const char *s)
{
    if (d->win <= 0 || !strcmp(s, d->info))
        return;
    strncpy(d->info, s, sizeof d->info - 1);
    d->info[sizeof d->info - 1] = 0;
    wind_set_str(d->win, WF_INFO, d->info);
}

void doc_info(Doc *d, int ix, int iy)
{
    char buf[96];

    if (ix >= 0)
        sprintf(buf, " %4d,%4d   %dx%d  %d colours  %d:1",
                ix, iy, d->img.w, d->img.h, d->img.ncol, d->zoom);
    else
        sprintf(buf, "            %dx%d  %d colours  %d:1",
                d->img.w, d->img.h, d->img.ncol, d->zoom);
    doc_info_text(d, buf);
}

static void clamp_scroll(Doc *d, const GRECT *wk)
{
    int vw = wk->g_w / d->zoom, vh = wk->g_h / d->zoom;
    int mx = d->img.w - vw, my = d->img.h - vh;

    if (mx < 0) mx = 0;
    if (my < 0) my = 0;
    if (d->sx > mx) d->sx = mx;
    if (d->sy > my) d->sy = my;
    if (d->sx < 0) d->sx = 0;
    if (d->sy < 0) d->sy = 0;
}

void doc_sliders(Doc *d)
{
    GRECT wk;
    long vw, vh, size, pos, maxs;

    if (d->win <= 0 || d->iconified)
        return;
    doc_get_work(d, &wk);
    vw = wk.g_w / d->zoom;
    vh = wk.g_h / d->zoom;
    if (vw > d->img.w) vw = d->img.w;
    if (vh > d->img.h) vh = d->img.h;

    size = vw * 1000L / d->img.w;
    if (size < 1) size = 1;
    maxs = d->img.w - vw;
    pos = maxs > 0 ? d->sx * 1000L / maxs : 0;
    wind_set(d->win, WF_HSLSIZE, (short)size, 0, 0, 0);
    wind_set(d->win, WF_HSLIDE, (short)pos, 0, 0, 0);

    size = vh * 1000L / d->img.h;
    if (size < 1) size = 1;
    maxs = d->img.h - vh;
    pos = maxs > 0 ? d->sy * 1000L / maxs : 0;
    wind_set(d->win, WF_VSLSIZE, (short)size, 0, 0, 0);
    wind_set(d->win, WF_VSLIDE, (short)pos, 0, 0, 0);
}

int doc_open_window(Doc *d)
{
    GRECT wk, o, maxw;
    short kind = NAME | CLOSER | FULLER | MOVER | INFO | SIZER |
                 UPARROW | DNARROW | VSLIDE | LFARROW | RTARROW | HSLIDE;

    if (g_iconify_ok)
        kind |= SMALLER;
    d->kind = kind;
    wind_calc_grect(WC_WORK, kind, &g_desk, &maxw);

    wk.g_x = maxw.g_x + 8 + (cascade % 6) * 16;
    wk.g_y = maxw.g_y + 8 + (cascade % 6) * 16;
    cascade++;
    wk.g_w = d->img.w * d->zoom;
    wk.g_h = d->img.h * d->zoom;
    if (wk.g_x + wk.g_w > maxw.g_x + maxw.g_w)
        wk.g_w = maxw.g_x + maxw.g_w - wk.g_x;
    if (wk.g_y + wk.g_h > maxw.g_y + maxw.g_h)
        wk.g_h = maxw.g_y + maxw.g_h - wk.g_y;
    if (wk.g_w < 64) wk.g_w = 64;
    if (wk.g_h < 32) wk.g_h = 32;
    wind_calc_grect(WC_BORDER, kind, &wk, &o);

    d->win = wind_create_grect(kind, &g_desk);
    if (d->win <= 0) {
        d->win = -1;
        msg_show("No more windows available.|Close a window and try again.");
        return 0;
    }
    doc_settitle(d);
    doc_info(d, -1, -1);
    wind_open_grect(d->win, &o);
    doc_sliders(d);
    if (!g_active)
        g_active = d;
    return 1;
}

void doc_destroy(Doc *d)
{
    Doc **pp;

    if (d->win > 0) {
        wind_close(d->win);
        wind_delete(d->win);
        d->win = -1;
    }
    for (pp = &g_docs; *pp; pp = &(*pp)->next)
        if (*pp == d) {
            *pp = d->next;
            break;
        }
    if (g_pick_doc == d)
        g_pick_doc = NULL;
    if (g_active == d)
        g_active = g_docs;
    if (g_paldoc == d) {
        screen_set_palette(NULL, 0);
        if (!g_quit) {
            screen_remap_all();
            docs_redraw_all();
            panels_redraw_all();
        }
    }
    image_free(&d->img);
    free(d->undo_pix);
    free(d);
    if (!g_quit) {
        palette_sync(0);
        palette_panel_refresh();
    }
}

int doc_screen_to_img(Doc *d, short mx, short my, int *ix, int *iy)
{
    GRECT wk;

    doc_get_work(d, &wk);
    if (mx < wk.g_x || my < wk.g_y || mx >= wk.g_x + wk.g_w ||
        my >= wk.g_y + wk.g_h)
        return 0;
    *ix = d->sx + (mx - wk.g_x) / d->zoom;
    *iy = d->sy + (my - wk.g_y) / d->zoom;
    return *ix < d->img.w && *iy < d->img.h;
}

static int fdiv(int a, int b)
{
    return a >= 0 ? a / b : -((-a + b - 1) / b);
}

void doc_screen_to_img_raw(Doc *d, short mx, short my, int *ix, int *iy)
{
    GRECT wk;

    doc_get_work(d, &wk);
    *ix = d->sx + fdiv(mx - wk.g_x, d->zoom);
    *iy = d->sy + fdiv(my - wk.g_y, d->zoom);
}

void doc_img_to_screen(Doc *d, int ix, int iy, short *x, short *y)
{
    GRECT wk;

    doc_get_work(d, &wk);
    *x = wk.g_x + (ix - d->sx) * d->zoom;
    *y = wk.g_y + (iy - d->sy) * d->zoom;
}

/* ---------- redraw ---------- */

typedef struct { Doc *d; short wx, wy; } DocCtx;

static void doc_fetch(void *c, int y, int x0, int n, short *out)
{
    DocCtx *dc = c;
    Doc *d = dc->d;
    int z = d->zoom, i, iy, rel, ix, sub;
    unsigned char *row;

    iy = d->sy + (y - dc->wy) / z;
    if (y < dc->wy || iy >= d->img.h) {
        for (i = 0; i < n; i++)
            out[i] = -1;
        return;
    }
    row = d->img.pix + (long)iy * d->img.w;
    rel = x0 - dc->wx;
    ix = d->sx + rel / z;
    sub = rel % z;
    for (i = 0; i < n; i++) {
        out[i] = ix < d->img.w ? row[ix] : -1;
        if (++sub == z) {
            sub = 0;
            ix++;
        }
    }
}

static void draw_iconified(Doc *d, const GRECT *wk, const GRECT *r)
{
    short pxy[4];
    char sn[24];

    pxy[0] = r->g_x; pxy[1] = r->g_y;
    pxy[2] = r->g_x + r->g_w - 1; pxy[3] = r->g_y + r->g_h - 1;
    vs_clip(g_vh, 1, pxy);
    ui_box(wk->g_x, wk->g_y, wk->g_w, wk->g_h, UI_WHITE, 0);
    ui_text(wk->g_x + 4, wk->g_y + 4, "FPaint", UI_BLACK);
    ui_text(wk->g_x + 4, wk->g_y + 6 + g_ch,
            d->path[0] ? name_short(d->path, sn, 20) : "Untitled", UI_BLACK);
    vs_clip(g_vh, 0, pxy);
}

void doc_redraw(Doc *d, const GRECT *area)
{
    GRECT wk, r, a;
    DocCtx ctx;

    if (d->win <= 0)
        return;
    doc_get_work(d, &wk);
    a = *area;
    if (!rc_intersect(&g_desk, &a) || !rc_intersect(&wk, &a))
        return;
    ctx.d = d;
    ctx.wx = wk.g_x;
    ctx.wy = wk.g_y;
    wind_update(BEG_UPDATE);
    graf_mouse(M_OFF, NULL);
    wind_get_grect(d->win, WF_FIRSTXYWH, &r);
    while (r.g_w > 0 && r.g_h > 0) {
        if (rc_intersect(&a, &r)) {
            if (d->iconified)
                draw_iconified(d, &wk, &r);
            else
                screen_blit(r.g_x, r.g_y, r.g_w, r.g_h, &d->map,
                            doc_fetch, &ctx);
        }
        wind_get_grect(d->win, WF_NEXTXYWH, &r);
    }
    graf_mouse(M_ON, NULL);
    wind_update(END_UPDATE);
}

void doc_redraw_full(Doc *d)
{
    GRECT wk;

    if (d->win <= 0)
        return;
    doc_get_work(d, &wk);
    doc_redraw(d, &wk);
}

void docs_redraw_all(void)
{
    Doc *d;

    for (d = g_docs; d; d = d->next)
        doc_redraw_full(d);
}

/* ---------- scrolling, sizing, magnification ---------- */

void doc_scroll(Doc *d, int nsx, int nsy)
{
    GRECT wk;
    int osx = d->sx, osy = d->sy;

    doc_get_work(d, &wk);
    d->sx = nsx;
    d->sy = nsy;
    clamp_scroll(d, &wk);
    if (d->sx != osx || d->sy != osy) {
        doc_sliders(d);
        doc_redraw(d, &wk);
    }
}

void doc_arrow(Doc *d, int how)
{
    GRECT wk;
    int vw, vh, line = 16 / d->zoom;

    if (line < 1)
        line = 1;
    doc_get_work(d, &wk);
    vw = wk.g_w / d->zoom;
    vh = wk.g_h / d->zoom;
    switch (how) {
    case 0: doc_scroll(d, d->sx, d->sy - vh); break;     /* page up */
    case 1: doc_scroll(d, d->sx, d->sy + vh); break;     /* page down */
    case 2: doc_scroll(d, d->sx, d->sy - line); break;
    case 3: doc_scroll(d, d->sx, d->sy + line); break;
    case 4: doc_scroll(d, d->sx - vw, d->sy); break;
    case 5: doc_scroll(d, d->sx + vw, d->sy); break;
    case 6: doc_scroll(d, d->sx - line, d->sy); break;
    case 7: doc_scroll(d, d->sx + line, d->sy); break;
    }
}

void doc_hslide(Doc *d, int pos)
{
    GRECT wk;
    long maxs;

    doc_get_work(d, &wk);
    maxs = d->img.w - wk.g_w / d->zoom;
    if (maxs < 0) maxs = 0;
    doc_scroll(d, (int)(pos * maxs / 1000), d->sy);
}

void doc_vslide(Doc *d, int pos)
{
    GRECT wk;
    long maxs;

    doc_get_work(d, &wk);
    maxs = d->img.h - wk.g_h / d->zoom;
    if (maxs < 0) maxs = 0;
    doc_scroll(d, d->sx, (int)(pos * maxs / 1000));
}

static void set_work_size(Doc *d, GRECT *wk)
{
    GRECT o;

    if (wk->g_w > d->img.w * d->zoom) wk->g_w = d->img.w * d->zoom;
    if (wk->g_h > d->img.h * d->zoom) wk->g_h = d->img.h * d->zoom;
    if (wk->g_w < 48) wk->g_w = 48;
    if (wk->g_h < 32) wk->g_h = 32;
    wind_calc_grect(WC_BORDER, d->kind, wk, &o);
    wind_set_grect(d->win, WF_CURRXYWH, &o);
}

void doc_sized(Doc *d, const GRECT *r)
{
    GRECT wk;
    int osx = d->sx, osy = d->sy;

    wind_calc_grect(WC_WORK, d->kind, r, &wk);
    set_work_size(d, &wk);
    d->fulled = 0;
    doc_get_work(d, &wk);
    clamp_scroll(d, &wk);
    doc_sliders(d);
    if (osx != d->sx || osy != d->sy)
        doc_redraw(d, &wk);
}

void doc_fulled(Doc *d)
{
    GRECT wk, cur;
    int osx = d->sx, osy = d->sy;

    wind_get_grect(d->win, WF_CURRXYWH, &cur);
    if (d->fulled) {
        wind_set_grect(d->win, WF_CURRXYWH, &d->prev);
        d->fulled = 0;
    } else {
        d->prev = cur;
        wind_calc_grect(WC_WORK, d->kind, &g_desk, &wk);
        set_work_size(d, &wk);
        d->fulled = 1;
    }
    doc_get_work(d, &wk);
    clamp_scroll(d, &wk);
    doc_sliders(d);
    if (osx != d->sx || osy != d->sy)
        doc_redraw(d, &wk);
}

void doc_set_zoom(Doc *d, int z, int cx, int cy)
{
    GRECT wk, mx;

    if (z < 1) z = 1;
    if (z > 16) z = 16;
    if (z == d->zoom)
        return;
    doc_get_work(d, &wk);
    d->zoom = z;
    /* shrink the window if the picture no longer fills it, grow it back
       up to the available space if it does */
    wind_calc_grect(WC_WORK, d->kind, &g_desk, &mx);
    {
        GRECT nw = wk;
        int maxw = mx.g_x + mx.g_w - wk.g_x, maxh = mx.g_y + mx.g_h - wk.g_y;
        nw.g_w = d->img.w * z < maxw ? d->img.w * z : maxw;
        nw.g_h = d->img.h * z < maxh ? d->img.h * z : maxh;
        if (nw.g_w != wk.g_w || nw.g_h != wk.g_h) {
            set_work_size(d, &nw);
            doc_get_work(d, &wk);
        }
    }
    d->sx = cx - wk.g_w / z / 2;
    d->sy = cy - wk.g_h / z / 2;
    clamp_scroll(d, &wk);
    doc_sliders(d);
    doc_info(d, -1, -1);
    doc_redraw(d, &wk);
}

/* ---------- modification tracking ---------- */

void doc_touch(Doc *d, int x0, int y0, int x1, int y1)
{
    if (x0 < 0) x0 = 0;
    if (y0 < 0) y0 = 0;
    if (x1 >= d->img.w) x1 = d->img.w - 1;
    if (y1 >= d->img.h) y1 = d->img.h - 1;
    if (x0 > x1 || y0 > y1)
        return;
    if (d->dx0 > d->dx1) {
        d->dx0 = x0; d->dy0 = y0; d->dx1 = x1; d->dy1 = y1;
    } else {
        if (x0 < d->dx0) d->dx0 = x0;
        if (y0 < d->dy0) d->dy0 = y0;
        if (x1 > d->dx1) d->dx1 = x1;
        if (y1 > d->dy1) d->dy1 = y1;
    }
}

void doc_flush(Doc *d)
{
    GRECT r;
    short x, y;

    if (d->dx0 > d->dx1)
        return;
    doc_img_to_screen(d, d->dx0, d->dy0, &x, &y);
    r.g_x = x;
    r.g_y = y;
    r.g_w = (d->dx1 - d->dx0 + 1) * d->zoom;
    r.g_h = (d->dy1 - d->dy0 + 1) * d->zoom;
    d->dx0 = 1;
    d->dx1 = 0;
    doc_redraw(d, &r);
}

void doc_snapshot(Doc *d)
{
    long n = (long)d->img.w * d->img.h;

    if (!d->undo_pix)
        d->undo_pix = malloc(n);
    if (!d->undo_pix) {
        d->undo_ok = 0;
        return;
    }
    memcpy(d->undo_pix, d->img.pix, n);
    memcpy(d->undo_pal, d->img.pal, sizeof d->undo_pal);
    d->undo_ncol = d->img.ncol;
    d->undo_ok = 1;
}

/* Undo swaps with the snapshot, so a second Undo redoes. */
void doc_undo(Doc *d)
{
    unsigned char *t;
    RGB tp[256];
    int n;

    if (!d->undo_ok || !d->undo_pix)
        return;
    t = d->img.pix;
    d->img.pix = d->undo_pix;
    d->undo_pix = t;
    memcpy(tp, d->img.pal, sizeof tp);
    memcpy(d->img.pal, d->undo_pal, sizeof tp);
    memcpy(d->undo_pal, tp, sizeof tp);
    n = d->img.ncol;
    d->img.ncol = d->undo_ncol;
    d->undo_ncol = n;
    doc_set_dirty(d, 1);
    doc_palette_changed(d);
}

void doc_palette_changed(Doc *d)
{
    d->dispal_ok = 0;
    if (d == g_paldoc && screen_has_clut()) {
        screen_set_palette(d, 1);
        screen_remap_all();
        docs_redraw_all();
        panels_redraw_all();
    } else {
        screen_map_doc(d);
        doc_redraw_full(d);
        palette_panel_refresh();
    }
}
