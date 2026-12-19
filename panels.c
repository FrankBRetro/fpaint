/*
 * Copyright (c) 2026 Frank Bullen
 * SPDX-License-Identifier: MIT
 * See LICENSE for the full licence text.
 */
/*
 * FPaint - the non-modal tool windows: tools, palette, brushes,
 * text/fonts, perspective, new picture and about.
 */
#include "fpaint.h"

#define BH ((short)(g_ch + 6))

static void place_right(Panel *p, short y)
{
    p->px = g_desk.g_x + g_desk.g_w - p->w - 12;
    p->py = y;
    p->placed = 1;
}

/* =========================== tools =========================== */

static Panel tp;
static const char *toolnames[T_COUNT] = {
    "Dot", "Draw", "Line", "Rect", "Box", "Oval",
    "Disc", "Fill", "Air", "Text", "Pick", "Brush"
};

static void tools_event(Panel *p, Widget *w, int ev, short mx, short my, short mb)
{
    (void)mx; (void)my; (void)mb;
    if (ev == PE_CLOSE) {
        panel_close(p);
        return;
    }
    if (ev != PE_CLICK || !w)
        return;
    if (w->group == 1) {
        set_tool(w->id);
        if (w->id == T_TEXT)
            textp_show();
    } else if (w->group == 2) {
        app_command(CMD_MODE_MATTE + (w->id - 100));
    } else if (w->id == 200)
        app_command(CMD_ZOOM_OUT);
    else if (w->id == 201)
        app_command(CMD_ZOOM_1);
    else if (w->id == 202)
        app_command(CMD_ZOOM_IN);
}

static void tools_build(void)
{
    short bw = 6 * g_cw, ih = ui_icon_h() + 6, y, i;
    Widget *w;
    static const char *modes[3] = { "Matte", "Color", "Repl" };

    if (ih < BH)
        ih = BH;
    memset(&tp, 0, sizeof tp);
    strcpy(tp.title, " Tools ");
    for (i = 0; i < T_COUNT; i++) {
        w = pw_add(&tp, WT_RADIO, i, 4 + (i % 3) * (bw + 2),
                   4 + (i / 3) * (ih + 2), bw, ih, toolnames[i]);
        w->group = 1;
        w->icon = tool_icons[i];
    }
    y = 4 + 4 * (ih + 2);
    pw_add(&tp, WT_LABEL, 300, 4, y, 3 * (bw + 2) - 2, g_ch + 4, toolnames[g_tool]);
    y += g_ch + 6;
    for (i = 0; i < 3; i++) {
        w = pw_add(&tp, WT_RADIO, 100 + i, 4 + i * (bw + 2), y, bw, BH, modes[i]);
        w->group = 2;
    }
    y += BH + 6;
    pw_add(&tp, WT_BUTTON, 200, 4, y, bw, BH, "-");
    pw_add(&tp, WT_BUTTON, 201, 4 + bw + 2, y, bw, BH, "1:1");
    pw_add(&tp, WT_BUTTON, 202, 4 + 2 * (bw + 2), y, bw, BH, "+");
    tp.w = 4 + 3 * (bw + 2) + 2;
    tp.h = y + BH + 4;
    tp.focus = -1;
    tp.event = tools_event;
    place_right(&tp, g_desk.g_y + g_ch + 8);
}

/* only redraw the widgets whose state really changed */
void tools_panel_refresh(void)
{
    int i;
    Widget *l;

    for (i = 0; i < tp.nwd; i++) {
        Widget *w = &tp.wd[i];
        int nv = w->val;
        if (w->group == 1)
            nv = (w->id == g_tool);
        else if (w->group == 2)
            nv = (w->id - 100 == g_mode);
        if (nv != w->val) {
            w->val = nv;
            panel_draw_widget(&tp, w);
        }
    }
    l = pw_find(&tp, 300);
    if (l && strcmp(l->label, toolnames[g_tool])) {
        strcpy(l->label, toolnames[g_tool]);
        panel_draw_widget(&tp, l);
    }
}

void tools_show(void)
{
    tools_panel_refresh();
    panel_open(&tp);
}

/* =========================== palette =========================== */

enum { PP_GRID = 1, PP_FGBG, PP_R, PP_G, PP_B, PP_SPREAD, PP_SWAP, PP_INFO, PP_DOCPAL };
static Panel pp;
static int pal_editing;
static char pal_info[32];

typedef struct { Doc *d; short gx, gy, gw, gh; int cols, rows; } GridCtx;

static void grid_geom(GridCtx *g, Widget *w, short x, short y)
{
    int n = g->d ? g->d->img.ncol : 16;

    g->gx = x; g->gy = y; g->gw = w->w; g->gh = w->h;
    g->cols = n < 16 ? n : 16;
    g->rows = (n + 15) / 16;
}

static int grid_index(GridCtx *g, short x, short y)
{
    int col = (x - g->gx) * g->cols / g->gw;
    int row = (y - g->gy) * g->rows / g->gh;
    int idx = row * g->cols + col;

    if (x < g->gx || y < g->gy || col >= g->cols || row >= g->rows)
        return -1;
    return (g->d && idx < g->d->img.ncol) ? idx : -1;
}

static void grid_fetch(void *c, int y, int x0, int n, short *out)
{
    GridCtx *g = c;
    int i, row, col, base, ncol = g->d ? g->d->img.ncol : 0;
    long next;

    if (y < g->gy || x0 < g->gx) {
        for (i = 0; i < n; i++)
            out[i] = (short)grid_index(g, (short)(x0 + i), (short)y);
        return;
    }
    row = (y - g->gy) * g->rows / g->gh;
    col = (x0 - g->gx) * g->cols / g->gw;
    next = g->gx + (long)(col + 1) * g->gw / g->cols;
    base = row * g->cols;
    for (i = 0; i < n; i++) {
        if (x0 + i >= next) {
            col++;
            next = g->gx + (long)(col + 1) * g->gw / g->cols;
        }
        out[i] = (short)((row < g->rows && col < g->cols && base + col < ncol) ?
                         base + col : -1);
    }
}

static void cell_rect(GridCtx *g, int idx, short *x, short *y, short *w, short *h)
{
    int col = idx % g->cols, row = idx / g->cols;

    *x = g->gx + (short)((long)col * g->gw / g->cols);
    *y = g->gy + (short)((long)row * g->gh / g->rows);
    *w = g->gx + (short)((long)(col + 1) * g->gw / g->cols) - *x;
    *h = g->gy + (short)((long)(row + 1) * g->gh / g->rows) - *y;
}

typedef struct { short x, y, w, h; } FgBgCtx;

static void fgbg_fetch(void *c, int y, int x0, int n, short *out)
{
    FgBgCtx *f = c;
    int i, inner;
    short ix = f->x + f->w / 4, iy = f->y + f->h / 4;

    for (i = 0; i < n; i++) {
        int x = x0 + i;
        inner = x >= ix && x < ix + f->w / 2 && y >= iy && y < iy + f->h / 2;
        out[i] = (short)(inner ? g_fg : g_bg);
    }
}

static void pal_draw(Panel *p, Widget *w, short x, short y)
{
    Doc *d = g_active;

    (void)p;
    if (!d || !doc_valid(d)) {
        ui_box(x, y, w->w, w->h, UI_DGREY, 1);
        return;
    }
    if (w->id == PP_GRID) {
        GridCtx g;
        short cx, cy, cw, ch;
        g.d = d;
        grid_geom(&g, w, x, y);
        ui_box(x, y, w->w, w->h, UI_DGREY, 0);
        screen_blit_clip(&g_clip, x, y, w->w, w->h, &d->map, grid_fetch, &g);
        if (g_bg < d->img.ncol) {
            cell_rect(&g, g_bg, &cx, &cy, &cw, &ch);
            ui_box(cx + 1, cy + 1, 5, 5, UI_WHITE, 1);
        }
        if (g_fg < d->img.ncol) {
            cell_rect(&g, g_fg, &cx, &cy, &cw, &ch);
            ui_frame(cx, cy, cw, ch, UI_BLACK);
            if (cw > 2 && ch > 2)
                ui_frame(cx + 1, cy + 1, cw - 2, ch - 2, UI_WHITE);
        }
    } else if (w->id == PP_FGBG) {
        FgBgCtx f;
        f.x = x; f.y = y; f.w = w->w; f.h = w->h;
        if (g_fg < d->img.ncol && g_bg < d->img.ncol)
            screen_blit_clip(&g_clip, x, y, w->w, w->h, &d->map, fgbg_fetch, &f);
        ui_frame(x, y, w->w, w->h, UI_BLACK);
    }
}

static void pal_sync_sliders(void)
{
    Doc *d = g_active;
    Widget *r = pw_find(&pp, PP_R), *g = pw_find(&pp, PP_G), *b = pw_find(&pp, PP_B);
    Widget *info = pw_find(&pp, PP_INFO);

    if (d && doc_valid(d) && g_fg < d->img.ncol) {
        r->val = d->img.pal[g_fg].r;
        g->val = d->img.pal[g_fg].g;
        b->val = d->img.pal[g_fg].b;
        sprintf(pal_info, "Colour %d of %d", g_fg, d->img.ncol);
    } else {
        r->val = g->val = b->val = 0;
        strcpy(pal_info, "No picture");
    }
    strcpy(info->label, pal_info);
}

static void pal_edit(Widget *w)
{
    Doc *d = g_active;
    RGB *c;

    if (!d || !doc_valid(d) || g_fg >= d->img.ncol)
        return;
    /* editing colours on a palette screen means the user wants to see
       the picture's own palette: switch it on */
    if (!g_docpal && screen_has_clut()) {
        Widget *dp = pw_find(&pp, PP_DOCPAL);
        g_docpal = 1;
        dp->val = 1;
        panel_draw_widget(&pp, dp);
        palette_sync(0);
    }
    if (!pal_editing) {
        doc_snapshot(d);
        pal_editing = 1;
    }
    c = &d->img.pal[g_fg];
    if (w->id == PP_R) c->r = (unsigned char)w->val;
    if (w->id == PP_G) c->g = (unsigned char)w->val;
    if (w->id == PP_B) c->b = (unsigned char)w->val;
    doc_set_dirty(d, 1);
    if (d == g_paldoc && screen_has_clut() && d->img.ncol <= g_npens) {
        screen_set_pen(g_fg, *c);           /* instant: just one pen */
    } else {
        d->dispal_ok = 0;
        if (d == g_paldoc)
            screen_set_palette(d, 1);
        screen_map_doc(d);
        doc_redraw_full(d);
    }
    panel_draw_widget(&pp, pw_find(&pp, PP_FGBG));
    panel_draw_widget(&pp, pw_find(&pp, PP_GRID));
}

static void pal_spread(void)
{
    Doc *d = g_active;
    int lo, hi, i, n;
    RGB a, b;

    if (!d || !doc_valid(d))
        return;
    lo = g_fg < g_bg ? g_fg : g_bg;
    hi = g_fg < g_bg ? g_bg : g_fg;
    if (hi >= d->img.ncol || hi - lo < 2) {
        msg_show("Select two colours at least|two apart (left and right|button) to spread between.");
        return;
    }
    doc_snapshot(d);
    a = d->img.pal[lo];
    b = d->img.pal[hi];
    n = hi - lo;
    for (i = 1; i < n; i++) {
        d->img.pal[lo + i].r = (unsigned char)(a.r + (long)(b.r - a.r) * i / n);
        d->img.pal[lo + i].g = (unsigned char)(a.g + (long)(b.g - a.g) * i / n);
        d->img.pal[lo + i].b = (unsigned char)(a.b + (long)(b.b - a.b) * i / n);
    }
    doc_set_dirty(d, 1);
    doc_palette_changed(d);
}

static void pal_event(Panel *p, Widget *w, int ev, short mx, short my, short mb)
{
    Doc *d = g_active;

    if (ev == PE_CLOSE) {
        panel_close(p);
        return;
    }
    if (!w)
        return;
    if (w->id == PP_GRID && ev == PE_CLICK && d && doc_valid(d)) {
        GridCtx g;
        short ox, oy;
        GRECT wk;
        int idx;
        wind_get_grect(p->win, WF_WORKXYWH, &wk);
        ox = wk.g_x + w->x;
        oy = wk.g_y + w->y;
        g.d = d;
        grid_geom(&g, w, ox, oy);
        idx = grid_index(&g, mx, my);
        if (idx < 0)
            return;
        if (mb & 2)
            g_bg = idx;
        else
            g_fg = idx;
        palette_panel_refresh();
    } else if (w->id >= PP_R && w->id <= PP_B) {
        if (ev == PE_CHANGE)
            pal_edit(w);
        else if (ev == PE_RELEASE && pal_editing) {
            pal_editing = 0;
            if (d && doc_valid(d))
                doc_palette_changed(d);
        }
    } else if (w->id == PP_DOCPAL && ev == PE_CLICK) {
        g_docpal = w->val;
        palette_sync(0);
    } else if (w->id == PP_SPREAD && ev == PE_CLICK) {
        pal_spread();
    } else if (w->id == PP_SWAP && ev == PE_CLICK) {
        int t = g_fg;
        g_fg = g_bg;
        g_bg = t;
        palette_panel_refresh();
    }
}

static void pal_build(void)
{
    short gw = 16 * (g_cw + 4), gh = 6 * g_ch, y, sx, sw;
    Widget *w;

    memset(&pp, 0, sizeof pp);
    strcpy(pp.title, " Palette ");
    pw_add(&pp, WT_CUSTOM, PP_GRID, 4, 4, gw, gh, NULL);
    y = gh + 8;
    pw_add(&pp, WT_CUSTOM, PP_FGBG, 4, y, 5 * g_cw, 3 * (BH + 2) - 2, NULL);
    sx = 4 + 5 * g_cw + 8;
    sw = gw + 4 - sx - 2 * g_cw;
    pw_add(&pp, WT_LABEL, 0, sx, y, 2 * g_cw, BH, "R");
    w = pw_add(&pp, WT_SLIDER, PP_R, sx + 2 * g_cw, y, sw, BH, NULL);
    w->max = 255;
    y += BH + 2;
    pw_add(&pp, WT_LABEL, 0, sx, y, 2 * g_cw, BH, "G");
    w = pw_add(&pp, WT_SLIDER, PP_G, sx + 2 * g_cw, y, sw, BH, NULL);
    w->max = 255;
    y += BH + 2;
    pw_add(&pp, WT_LABEL, 0, sx, y, 2 * g_cw, BH, "B");
    w = pw_add(&pp, WT_SLIDER, PP_B, sx + 2 * g_cw, y, sw, BH, NULL);
    w->max = 255;
    y += BH + 4;
    pw_add(&pp, WT_BUTTON, PP_SPREAD, 4, y, 8 * g_cw, BH, "Spread");
    pw_add(&pp, WT_BUTTON, PP_SWAP, 8 + 8 * g_cw, y, 8 * g_cw, BH, "Swap");
    pw_add(&pp, WT_LABEL, PP_INFO, 16 + 16 * g_cw, y, gw - 16 * g_cw - 12, BH, "");
    y += BH + 4;
    w = pw_add(&pp, WT_CHECK, PP_DOCPAL, 4, y, gw, BH, "Use picture palette");
    w->disabled = !screen_has_clut();
    pp.w = gw + 8;
    pp.h = y + BH + 4;
    pp.focus = -1;
    pp.event = pal_event;
    pp.draw = pal_draw;
    place_right(&pp, tp.py + tp.h + 2 * g_ch + 12);
}

void palette_panel_refresh(void)
{
    if (!pp.title[0])
        return;
    pal_sync_sliders();
    pw_find(&pp, PP_DOCPAL)->val = g_docpal;
    panel_redraw_full(&pp);
}

void palette_show(void)
{
    pal_sync_sliders();
    panel_open(&pp);
}

/* =========================== brushes =========================== */

enum { BP_ROUND = 1, BP_SQUARE, BP_SIZE, BP_BUILTIN, BP_PREVIEW, BP_INFO };
static Panel bp;
static char bp_info[40];
static ColourMap bp_map;

typedef struct { short x, y, w, h, ox, oy; long num, den; } BPCtx;

static void bp_fetch(void *c, int y, int x0, int n, short *out)
{
    BPCtx *b = c;
    const Brush *br = g_use_custom ? &g_custom : &g_builtin;
    int i, by = (int)((long)(y - b->oy) * b->den / b->num);

    for (i = 0; i < n; i++) {
        int bx = (int)((long)(x0 + i - b->ox) * b->den / b->num);
        long k;
        out[i] = -1;
        if (x0 + i < b->ox || y < b->oy || bx >= br->w || by >= br->h)
            continue;
        k = (long)by * br->w + bx;
        if (br->mask[k])
            out[i] = g_use_custom ? br->pix[k] : 1;
    }
}

static void bp_draw(Panel *p, Widget *w, short x, short y)
{
    const Brush *br = g_use_custom ? &g_custom : &g_builtin;
    static const RGB bw[2] = { { 255, 255, 255 }, { 0, 0, 0 } };
    BPCtx c;

    (void)p;
    ui_box(x, y, w->w, w->h, UI_WHITE, 1);
    if (!br->mask || br->w <= 0 || br->h <= 0)
        return;
    if (g_use_custom)
        screen_map_pal(g_custom.pal, g_custom.ncol, &bp_map, 0);
    else
        screen_map_pal(bw, 2, &bp_map, 0);
    if ((long)br->w * (w->h - 4) > (long)br->h * (w->w - 4)) {
        c.num = w->w - 4;
        c.den = br->w;
    } else {
        c.num = w->h - 4;
        c.den = br->h;
    }
    if (c.num > 8 * c.den)
        c.num = 8 * c.den;
    c.w = (short)(br->w * c.num / c.den);
    c.h = (short)(br->h * c.num / c.den);
    if (c.w < 1) c.w = 1;
    if (c.h < 1) c.h = 1;
    c.ox = x + (w->w - c.w) / 2;
    c.oy = y + (w->h - c.h) / 2;
    {
        GRECT inner;
        inner.g_x = x + 1; inner.g_y = y + 1;
        inner.g_w = w->w - 2; inner.g_h = w->h - 2;
        if (rc_intersect(&g_clip, &inner))
            screen_blit_clip(&inner, c.ox, c.oy, c.w, c.h, &bp_map, bp_fetch, &c);
    }
}

static void bp_event(Panel *p, Widget *w, int ev, short mx, short my, short mb)
{
    (void)mx; (void)my; (void)mb;
    if (ev == PE_CLOSE) {
        panel_close(p);
        return;
    }
    if (!w)
        return;
    if ((w->id == BP_ROUND || w->id == BP_SQUARE) && ev == PE_CLICK) {
        g_bshape = (w->id == BP_SQUARE);
        g_use_custom = 0;
        brush_build_builtin();
        brush_panel_refresh();
    } else if (w->id == BP_SIZE && (ev == PE_CHANGE || ev == PE_RELEASE)) {
        g_bsize = w->val;
        g_use_custom = 0;
        brush_build_builtin();
        if (ev == PE_RELEASE)
            brush_panel_refresh();
        else
            panel_draw_widget(&bp, pw_find(&bp, BP_PREVIEW));
    } else if (w->id == BP_BUILTIN && ev == PE_CLICK) {
        brush_restore_builtin();
    }
}

static void brushp_build(void)
{
    short bw = 8 * g_cw, pw = 2 * bw + 4, y = 4;
    Widget *w;

    memset(&bp, 0, sizeof bp);
    strcpy(bp.title, " Brushes ");
    w = pw_add(&bp, WT_RADIO, BP_ROUND, 4, y, bw, BH, "Round");
    w->group = 1;
    w = pw_add(&bp, WT_RADIO, BP_SQUARE, 8 + bw, y, bw, BH, "Square");
    w->group = 1;
    y += BH + 4;
    w = pw_add(&bp, WT_SLIDER, BP_SIZE, 4, y, pw, BH, NULL);
    w->min = 1;
    w->max = 32;
    y += BH + 4;
    pw_add(&bp, WT_CUSTOM, BP_PREVIEW, 4, y, pw, 5 * g_ch, NULL);
    y += 5 * g_ch + 4;
    pw_add(&bp, WT_LABEL, BP_INFO, 4, y, pw, g_ch, "");
    y += g_ch + 4;
    pw_add(&bp, WT_BUTTON, BP_BUILTIN, 4, y, pw, BH, "Built-in brush");
    bp.w = pw + 8;
    bp.h = y + BH + 4;
    bp.focus = -1;
    bp.event = bp_event;
    bp.draw = bp_draw;
    bp.px = g_desk.g_x + g_desk.g_w - tp.w - bp.w - 40;
    bp.py = g_desk.g_y + g_ch + 8;
    bp.placed = 1;
}

void brush_panel_refresh(void)
{
    Widget *w;

    if (!bp.title[0])
        return;
    pw_find(&bp, BP_ROUND)->val = !g_use_custom && g_bshape == 0;
    pw_find(&bp, BP_SQUARE)->val = !g_use_custom && g_bshape == 1;
    pw_find(&bp, BP_SIZE)->val = g_bsize;
    w = pw_find(&bp, BP_INFO);
    if (g_use_custom)
        sprintf(bp_info, "Custom %d x %d", g_custom.w, g_custom.h);
    else
        sprintf(bp_info, "%s, size %d", g_bshape ? "Square" : "Round", g_bsize);
    strcpy(w->label, bp_info);
    panel_redraw_full(&bp);
}

void brushp_show(void)
{
    brush_panel_refresh();
    panel_open(&bp);
}

/* =========================== text =========================== */

enum { XP_EDIT = 1, XP_LIST, XP_UP, XP_DOWN, XP_SIZE, XP_INFO };
#define XP_ROWS 6
static Panel xp;

static void xp_draw(Panel *p, Widget *w, short x, short y)
{
    int r;

    (void)p;
    ui_box(x, y, w->w, w->h, UI_WHITE, 1);
    for (r = 0; r < XP_ROWS; r++) {
        int idx = g_font_top + r;
        short ry = y + 2 + r * (g_ch + 2);
        char name[40];
        if (idx >= g_nfonts)
            break;
        strncpy(name, g_fonts[idx].name, (w->w - 8) / g_cw);
        name[(w->w - 8) / g_cw] = 0;
        if (idx == g_font_sel) {
            ui_box(x + 2, ry, w->w - 4, g_ch + 2, UI_BLACK, 0);
            ui_text(x + 4, ry + 1, name, UI_WHITE);
        } else
            ui_text(x + 4, ry + 1, name, UI_BLACK);
    }
}

static void xp_event(Panel *p, Widget *w, int ev, short mx, short my, short mb)
{
    (void)mx; (void)mb;
    if (ev == PE_CLOSE) {
        panel_close(p);
        return;
    }
    if (!w)
        return;
    switch (w->id) {
    case XP_EDIT:
        g_text_dirty = 1;
        if (ev == PE_ENTER)
            set_tool(T_TEXT);
        break;
    case XP_LIST:
        if (ev == PE_CLICK) {
            GRECT wk;
            int r;
            wind_get_grect(p->win, WF_WORKXYWH, &wk);
            r = (my - wk.g_y - w->y - 2) / (g_ch + 2);
            if (r >= 0 && r < XP_ROWS && g_font_top + r < g_nfonts) {
                g_font_sel = g_font_top + r;
                g_text_dirty = 1;
                panel_draw_widget(p, w);
                set_tool(T_TEXT);
            }
        }
        break;
    case XP_UP:
        if (g_font_top > 0) {
            g_font_top--;
            panel_draw_widget(p, pw_find(p, XP_LIST));
        }
        break;
    case XP_DOWN:
        if (g_font_top + XP_ROWS < g_nfonts) {
            g_font_top++;
            panel_draw_widget(p, pw_find(p, XP_LIST));
        }
        break;
    case XP_SIZE:
        g_font_size = w->val;
        g_text_dirty = 1;
        break;
    }
}

static void textp_build(void)
{
    short pw = 26 * g_cw, y = 4;
    Widget *w;

    memset(&xp, 0, sizeof xp);
    strcpy(xp.title, " Text ");
    w = pw_add(&xp, WT_EDIT, XP_EDIT, 4, y, pw, BH, NULL);
    w->text = g_text;
    w->textmax = sizeof g_text - 1;
    y += BH + 4;
    pw_add(&xp, WT_CUSTOM, XP_LIST, 4, y, pw - 4 * g_cw - 4,
           XP_ROWS * (g_ch + 2) + 4, NULL);
    pw_add(&xp, WT_BUTTON, XP_UP, pw - 4 * g_cw + 4, y, 4 * g_cw, BH, "Up");
    pw_add(&xp, WT_BUTTON, XP_DOWN, pw - 4 * g_cw + 4, y + BH + 4, 4 * g_cw, BH, "Dn");
    y += XP_ROWS * (g_ch + 2) + 8;
    pw_add(&xp, WT_LABEL, 0, 4, y, 6 * g_cw, BH, "Points");
    w = pw_add(&xp, WT_SLIDER, XP_SIZE, 4 + 7 * g_cw, y, pw - 7 * g_cw, BH, NULL);
    w->min = 4;
    w->max = 96;
    w->val = g_font_size;
    y += BH + 4;
    pw_add(&xp, WT_LABEL, XP_INFO, 4, y, pw, g_ch,
           g_gdos ? "GDOS fonts" : "No GDOS: system font only");
    xp.w = pw + 8;
    xp.h = y + g_ch + 6;
    xp.focus = 0;
    xp.event = xp_event;
    xp.draw = xp_draw;
}

void text_panel_refresh(void)
{
    if (!xp.title[0])
        return;
    pw_find(&xp, XP_SIZE)->val = g_font_size;
    panel_redraw_full(&xp);
}

void textp_show(void)
{
    fonts_ensure();
    text_panel_refresh();
    xp.focus = 0;
    panel_open(&xp);
}

/* =========================== perspective =========================== */

enum { PS_X = 1, PS_Y, PS_Z, PS_D, PS_PREVIEW, PS_APPLY, PS_RESET };
static Panel ps;

static void ps_values(int *ax, int *ay, int *az, int *dp)
{
    *ax = pw_find(&ps, PS_X)->val;
    *ay = pw_find(&ps, PS_Y)->val;
    *az = pw_find(&ps, PS_Z)->val;
    *dp = pw_find(&ps, PS_D)->val;
}

static void ps_draw(Panel *p, Widget *w, short x, short y)
{
    int ax, ay, az, dp, i, bw = 32, bh = 32;
    double q[8], minx = 1e9, maxx = -1e9, miny = 1e9, maxy = -1e9, sc;
    short pl[10];

    (void)p;
    ui_box(x, y, w->w, w->h, UI_WHITE, 1);
    if (g_persp_ok && g_persp_src.w > 0) {
        bw = g_persp_src.w;
        bh = g_persp_src.h;
    }
    ps_values(&ax, &ay, &az, &dp);
    persp_corners(bw, bh, ax, ay, az, dp, q);
    for (i = 0; i < 4; i++) {
        if (q[i * 2] < minx) minx = q[i * 2];
        if (q[i * 2] > maxx) maxx = q[i * 2];
        if (q[i * 2 + 1] < miny) miny = q[i * 2 + 1];
        if (q[i * 2 + 1] > maxy) maxy = q[i * 2 + 1];
    }
    sc = (w->w - 12) / (maxx - minx + 1);
    if ((w->h - 12) / (maxy - miny + 1) < sc)
        sc = (w->h - 12) / (maxy - miny + 1);
    for (i = 0; i < 5; i++) {
        int k = i & 3;
        pl[i * 2] = x + w->w / 2 + (short)((q[k * 2] - (minx + maxx) / 2) * sc);
        pl[i * 2 + 1] = y + w->h / 2 + (short)((q[k * 2 + 1] - (miny + maxy) / 2) * sc);
    }
    vswr_mode(g_vh, MD_REPLACE);
    vsl_color(g_vh, g_ui[UI_BLACK]);
    vsl_width(g_vh, 1);
    v_pline(g_vh, 5, pl);
    /* mark the brush's top edge so the orientation is visible */
    vsl_width(g_vh, 3);
    v_pline(g_vh, 2, pl);
    vsl_width(g_vh, 1);
}

static void ps_event(Panel *p, Widget *w, int ev, short mx, short my, short mb)
{
    int ax, ay, az, dp;

    (void)mx; (void)my; (void)mb;
    if (ev == PE_CLOSE) {
        panel_close(p);
        return;
    }
    if (!w)
        return;
    if (w->id >= PS_X && w->id <= PS_D) {
        if (ev == PE_CHANGE || ev == PE_RELEASE)
            panel_draw_widget(p, pw_find(p, PS_PREVIEW));
    } else if (w->id == PS_APPLY && ev == PE_CLICK) {
        ps_values(&ax, &ay, &az, &dp);
        brush_perspective(ax, ay, az, dp);
    } else if (w->id == PS_RESET && ev == PE_CLICK) {
        pw_find(p, PS_X)->val = 0;
        pw_find(p, PS_Y)->val = 0;
        pw_find(p, PS_Z)->val = 0;
        pw_find(p, PS_D)->val = 200;
        brush_restore_original();
        panel_redraw_full(p);
    }
}

static void persp_build(void)
{
    short pw = 24 * g_cw, y = 4, lw = 6 * g_cw, i;
    static const char *names[4] = { "X", "Y", "Z", "Depth" };
    Widget *w;

    memset(&ps, 0, sizeof ps);
    strcpy(ps.title, " Perspective ");
    for (i = 0; i < 4; i++) {
        pw_add(&ps, WT_LABEL, 0, 4, y, lw, BH, names[i]);
        w = pw_add(&ps, WT_SLIDER, PS_X + i, 4 + lw, y, pw - lw, BH, NULL);
        if (i < 3) {
            w->min = -180;
            w->max = 180;
            w->val = 0;
        } else {
            w->min = 30;
            w->max = 800;
            w->val = 200;
        }
        y += BH + 3;
    }
    y += 2;
    pw_add(&ps, WT_CUSTOM, PS_PREVIEW, 4, y, pw, 6 * g_ch, NULL);
    y += 6 * g_ch + 4;
    pw_add(&ps, WT_BUTTON, PS_APPLY, 4, y, pw / 2 - 2, BH, "Apply");
    pw_add(&ps, WT_BUTTON, PS_RESET, 4 + pw / 2 + 2, y, pw / 2 - 2, BH, "Reset");
    ps.w = pw + 8;
    ps.h = y + BH + 4;
    ps.focus = -1;
    ps.event = ps_event;
    ps.draw = ps_draw;
}

void persp_panel_refresh(void)
{
    if (ps.title[0])
        panel_redraw_full(&ps);
}

void persp_show(void)
{
    if (!g_use_custom)
        msg_show("Perspective works on a custom|brush. Pick one up with the|Brush tool, then press Apply.");
    panel_open(&ps);
}

/* =========================== new picture =========================== */

enum { NP_W = 1, NP_H, NP_CREATE, NP_COL = 10 };
static Panel np;
static char np_w[6] = "320", np_h[6] = "200";
static const int np_cols[8] = { 2, 4, 8, 16, 32, 64, 128, 256 };

static void np_create(void)
{
    int w = atoi(np_w), h = atoi(np_h), i, n = 16;

    for (i = 0; i < 8; i++)
        if (pw_find(&np, NP_COL + i)->val)
            n = np_cols[i];
    if (w < 1 || h < 1 || w > MAXDIM || h > MAXDIM) {
        msg_show("Width and height must be|between 1 and %d.", MAXDIM);
        return;
    }
    panel_close(&np);
    doc_new(w, h, n);
    palette_sync(0);
}

static void np_event(Panel *p, Widget *w, int ev, short mx, short my, short mb)
{
    (void)mx; (void)my; (void)mb;
    if (ev == PE_CLOSE) {
        panel_close(p);
        return;
    }
    if (!w)
        return;
    if ((w->id == NP_CREATE && ev == PE_CLICK) || ev == PE_ENTER)
        np_create();
}

static void newpic_build(void)
{
    short y = 4, x, i, cw = 5 * g_cw;
    Widget *w;
    char lab[8];

    memset(&np, 0, sizeof np);
    strcpy(np.title, " New picture ");
    pw_add(&np, WT_LABEL, 0, 4, y, 8 * g_cw, BH, "Width");
    w = pw_add(&np, WT_EDIT, NP_W, 4 + 8 * g_cw, y, 7 * g_cw, BH, NULL);
    w->text = np_w;
    w->textmax = 4;
    y += BH + 4;
    pw_add(&np, WT_LABEL, 0, 4, y, 8 * g_cw, BH, "Height");
    w = pw_add(&np, WT_EDIT, NP_H, 4 + 8 * g_cw, y, 7 * g_cw, BH, NULL);
    w->text = np_h;
    w->textmax = 4;
    y += BH + 4;
    pw_add(&np, WT_LABEL, 0, 4, y, 8 * g_cw, BH, "Colours");
    y += BH + 2;
    for (i = 0; i < 8; i++) {
        x = 4 + (i % 4) * (cw + 2);
        sprintf(lab, "%d", np_cols[i]);
        w = pw_add(&np, WT_RADIO, NP_COL + i, x, y + (i / 4) * (BH + 2), cw, BH, lab);
        w->group = 1;
    }
    y += 2 * (BH + 2) + 4;
    pw_add(&np, WT_BUTTON, NP_CREATE, 4, y, 4 * (cw + 2) - 2, BH, "Create");
    np.w = 4 * (cw + 2) + 6;
    np.h = y + BH + 4;
    np.focus = 0;
    np.event = np_event;
    for (i = 0; i < 8; i++)
        pw_find(&np, NP_COL + i)->val = 0;
}

void newpic_show(void)
{
    int i, want = g_planes >= 8 ? 256 : (g_planes < 1 ? 2 : 1 << g_planes);

    if (np.win <= 0)
        for (i = 0; i < 8; i++)
            pw_find(&np, NP_COL + i)->val = (np_cols[i] == want);
    np.focus = 1;               /* index of the width edit field */
    panel_open(&np);
}

/* =========================== about =========================== */

void about_show(void)
{
    msg_show("FPaint " FP_VERSION "|"
             "A GEM paint program for TOS, MultiTOS and MiNT||"
             "Screen: %d planes, %d pens, %s|"
             "GDOS: %s",
             g_planes, g_npens,
             g_pixfmt == PF_TRUE ? "true colour" :
             g_pixfmt == PF_PACKED ? "packed pixels" : "bitplanes",
             g_gdos ? "available" : "not loaded");
}

void panels_init(void)
{
    tools_build();
    pal_build();
    brushp_build();
    textp_build();
    persp_build();
    newpic_build();
}
