/*
 * Copyright (c) 2026 Frank Bullen
 * SPDX-License-Identifier: MIT
 * See LICENSE for the full licence text.
 */
/*
 * FPaint - user interface toolkit: menu bar built at run time,
 * non-modal panel windows with simple widgets, progress window,
 * message and question windows.
 */
#include "fpaint.h"
#include <stdarg.h>
#include <time.h>

GRECT g_clip;
static Panel *plist;

/* ======================= menu bar ======================= */

typedef struct { const char *text; int cmd; } MDef;

static const char *mtitles[] = {
    " FPaint ", " File ", " Edit ", " Brush ", " Mode ", " View ", NULL
};

static const MDef m_file[] = {
    { "  New...          ^N ", CMD_NEW },
    { "  Open...         ^O ", CMD_OPEN },
    { "-", 0 },
    { "  Save            ^S ", CMD_SAVE },
    { "  Save as...         ", CMD_SAVEAS },
    { "  Close           ^W ", CMD_CLOSE },
    { "-", 0 },
    { "  Print (GDOS)    ^P ", CMD_PRINT },
    { "-", 0 },
    { "  Quit            ^Q ", CMD_QUIT },
    { NULL, 0 }
};
static const MDef m_edit[] = {
    { "  Undo            ^Z ", CMD_UNDO },
    { "-", 0 },
    { "  Cut             ^X ", CMD_CUT },
    { "  Copy            ^C ", CMD_COPY },
    { "  Paste           ^V ", CMD_PASTE },
    { "-", 0 },
    { "  Clear page         ", CMD_CLEAR },
    { "  Picture to brush   ", CMD_SELALL },
    { NULL, 0 }
};
static const MDef m_brush[] = {
    { "  Built-in brush     .  ", CMD_BR_BUILTIN },
    { "-", 0 },
    { "  Flip horizontal    x  ", CMD_BR_FLIPH },
    { "  Flip vertical      y  ", CMD_BR_FLIPV },
    { "  Rotate 90 degrees  z  ", CMD_BR_ROT90 },
    { "  Double size        H  ", CMD_BR_DOUBLE },
    { "  Halve size         h  ", CMD_BR_HALVE },
    { "  Perspective...     p  ", CMD_BR_PERSP },
    { "-", 0 },
    { "  Load brush...         ", CMD_BR_LOAD },
    { "  Save brush...         ", CMD_BR_SAVE },
    { NULL, 0 }
};
static const MDef m_mode[] = {
    { "  Matte     F1 ", CMD_MODE_MATTE },
    { "  Color     F2 ", CMD_MODE_COLOR },
    { "  Replace   F3 ", CMD_MODE_REPLACE },
    { NULL, 0 }
};
static const MDef m_view[] = {
    { "  Zoom in           > ", CMD_ZOOM_IN },
    { "  Zoom out          < ", CMD_ZOOM_OUT },
    { "  Actual size       = ", CMD_ZOOM_1 },
    { "-", 0 },
    { "  Tools               ", CMD_SHOW_TOOLS },
    { "  Palette             ", CMD_SHOW_PAL },
    { "  Brushes             ", CMD_SHOW_BRUSH },
    { "  Text and fonts      ", CMD_SHOW_TEXT },
    { "  Perspective         ", CMD_SHOW_PERSP },
    { NULL, 0 }
};
static const MDef *mdefs[] = { NULL, m_file, m_edit, m_brush, m_mode, m_view };

static OBJECT *mtree;
static int *mcmd;
static int mcount;
static char about_str[] = "  About FPaint...  ";
static char deskacc_str[] = "  Desk Accessory   ";

static void mset(int i, int type, int next, int head, int tail,
                 short x, short y, short w, short h)
{
    OBJECT *o = &mtree[i];

    o->ob_next = next;
    o->ob_head = head;
    o->ob_tail = tail;
    o->ob_type = type;
    o->ob_flags = 0;
    o->ob_state = 0;
    o->ob_x = x;
    o->ob_y = y;
    o->ob_width = w;
    o->ob_height = h;
}

static char *make_sep(int len)
{
    char *s = malloc(len + 1);

    if (s) {
        memset(s, '-', len);
        s[len] = 0;
    }
    return s;
}

OBJECT *menu_build(void)
{
    int nt = 0, i, j, n[8], tx[8], total, titlex, scr, cur, last_box = 0;
    short barh = g_ch + 3;

    while (mtitles[nt])
        nt++;
    n[0] = 8;                               /* about, separator, 6 DAs */
    for (i = 1; i < nt; i++) {
        for (j = 0; mdefs[i][j].text; j++)
            ;
        n[i] = j;
    }
    total = 3 + nt + 1 + nt;
    for (i = 0; i < nt; i++)
        total += n[i];
    mtree = calloc(total, sizeof(OBJECT));
    mcmd = calloc(total, sizeof(int));
    if (!mtree || !mcmd)
        return NULL;
    mcount = total;
    scr = 3 + nt;

    mset(0, G_IBOX, -1, 1, scr, 0, 0, g_scrw, g_scrh);
    mset(1, G_BOX, scr, 2, 2, 0, 0, g_scrw, barh);
    mtree[1].ob_spec.index = 0x00001100L;

    titlex = 0;
    for (i = 0; i < nt; i++) {
        int o = 3 + i, w = (int)strlen(mtitles[i]) * g_cw;
        mset(o, G_TITLE, i == nt - 1 ? 2 : o + 1, -1, -1, titlex, 0, w, barh);
        mtree[o].ob_spec.free_string = (char *)mtitles[i];
        tx[i] = titlex;
        titlex += w;
    }
    mset(2, G_IBOX, 1, 3, 2 + nt, 2 * g_cw, 0, titlex, barh);

    cur = scr + 1;
    mset(scr, G_IBOX, 0, cur, -1, 0, barh, g_scrw, g_scrh - barh);
    for (i = 0; i < nt; i++) {
        int box = cur, maxw = 0, bx, len;
        for (j = 0; j < n[i]; j++) {
            if (i == 0)
                len = (int)strlen(j == 0 ? about_str : deskacc_str);
            else
                len = (int)strlen(mdefs[i][j].text);
            if (len > maxw)
                maxw = len;
        }
        bx = 2 * g_cw + tx[i];
        if (bx + maxw * g_cw > g_scrw)
            bx = g_scrw - maxw * g_cw - 2;
        mset(box, G_BOX, 0, box + 1, box + n[i], bx, 0, maxw * g_cw, n[i] * g_ch);
        mtree[box].ob_spec.index = 0x00FF1100L;
        for (j = 0; j < n[i]; j++) {
            int o = box + 1 + j;
            const char *t;
            int cmd = 0;
            mset(o, G_STRING, j == n[i] - 1 ? box : o + 1, -1, -1,
                 0, j * g_ch, maxw * g_cw, g_ch);
            if (i == 0) {
                t = j == 0 ? about_str : (j == 1 ? "-" : deskacc_str);
                if (j == 0)
                    cmd = CMD_ABOUT;
            } else {
                t = mdefs[i][j].text;
                cmd = mdefs[i][j].cmd;
            }
            if (t[0] == '-') {
                char *s = make_sep(maxw);
                mtree[o].ob_spec.free_string = s ? s : (char *)"-";
                mtree[o].ob_state = OS_DISABLED;
            } else
                mtree[o].ob_spec.free_string = (char *)t;
            mcmd[o] = cmd;
        }
        cur = box + n[i] + 1;
        mtree[box].ob_next = (i == nt - 1) ? scr : cur;
        last_box = box;
    }
    mtree[scr].ob_tail = last_box;
    mtree[total - 1].ob_flags |= OF_LASTOB;
    return mtree;
}

int menu_cmd(short obj)
{
    return (obj >= 0 && obj < mcount) ? mcmd[obj] : CMD_NONE;
}

short menu_obj(int cmd)
{
    int i;

    for (i = 0; i < mcount; i++)
        if (mcmd[i] == cmd)
            return (short)i;
    return 0;
}

/* ======================= drawing helpers ======================= */

void ui_box(short x, short y, short w, short h, int fill, int border)
{
    short p[10];

    if (w <= 0 || h <= 0)
        return;
    vswr_mode(g_vh, MD_REPLACE);
    vsf_interior(g_vh, FIS_SOLID);
    vsf_color(g_vh, g_ui[fill]);
    vsf_perimeter(g_vh, 0);
    p[0] = x; p[1] = y; p[2] = x + w - 1; p[3] = y + h - 1;
    vr_recfl(g_vh, p);
    if (border)
        ui_frame(x, y, w, h, UI_BLACK);
}

void ui_frame(short x, short y, short w, short h, int pen)
{
    short p[10];

    vswr_mode(g_vh, MD_REPLACE);
    vsl_color(g_vh, g_ui[pen]);
    vsl_width(g_vh, 1);
    vsl_type(g_vh, 1);
    p[0] = x;         p[1] = y;
    p[2] = x + w - 1; p[3] = y;
    p[4] = x + w - 1; p[5] = y + h - 1;
    p[6] = x;         p[7] = y + h - 1;
    p[8] = x;         p[9] = y;
    v_pline(g_vh, 5, p);
}

void ui_text(short x, short y, const char *s, int pen)
{
    short d;

    vswr_mode(g_vh, MD_TRANS);
    vst_color(g_vh, g_ui[pen]);
    vst_effects(g_vh, 0);
    vst_alignment(g_vh, 0, 5, &d, &d);
    v_gtext(g_vh, x, y, s);
}

/* icon height: halved on screens with tall pixels (ST medium res) */
short ui_icon_h(void)
{
    return g_tallpix ? 8 : 16;
}

/* Draw a 16x16 mono icon in a pen, clipped to g_clip (raster copies
   ignore vs_clip). */
void ui_icon(short x, short y, const unsigned short *icon, int pen)
{
    static unsigned short buf[16];
    MFDB src, scr;
    GRECT a;
    short pxy[8], cols[2], h = ui_icon_h(), i;

    for (i = 0; i < h; i++)
        buf[i] = g_tallpix ? (icon[i * 2] | icon[i * 2 + 1]) : icon[i];
    a.g_x = x; a.g_y = y; a.g_w = 16; a.g_h = h;
    if (!rc_intersect(&g_clip, &a))
        return;
    memset(&src, 0, sizeof src);
    memset(&scr, 0, sizeof scr);
    src.fd_addr = buf;
    src.fd_w = 16;
    src.fd_h = h;
    src.fd_wdwidth = 1;
    src.fd_nplanes = 1;
    pxy[0] = a.g_x - x;
    pxy[1] = a.g_y - y;
    pxy[2] = pxy[0] + a.g_w - 1;
    pxy[3] = pxy[1] + a.g_h - 1;
    pxy[4] = a.g_x;
    pxy[5] = a.g_y;
    pxy[6] = a.g_x + a.g_w - 1;
    pxy[7] = a.g_y + a.g_h - 1;
    cols[0] = g_ui[pen];
    cols[1] = g_ui[UI_WHITE];
    vrt_cpyfm(g_vh, MD_TRANS, pxy, &src, &scr, cols);
}

static void ui_text_centre(short x, short y, short w, short h,
                           const char *s, int pen)
{
    short tw = (short)strlen(s) * g_cw;

    ui_text(x + (w - tw) / 2, y + (h - g_ch) / 2, s, pen);
}

/* ======================= panels ======================= */

Widget *pw_add(Panel *p, int type, int id, short x, short y, short w,
               short h, const char *label)
{
    Widget *wd;

    if (p->nwd >= PANEL_MAXW)
        return NULL;
    wd = &p->wd[p->nwd++];
    memset(wd, 0, sizeof *wd);
    wd->type = type;
    wd->id = id;
    wd->x = x; wd->y = y; wd->w = w; wd->h = h;
    wd->max = 100;
    if (label)
        strncpy(wd->label, label, sizeof wd->label - 1);
    return wd;
}

Widget *pw_find(Panel *p, int id)
{
    int i;

    for (i = 0; i < p->nwd; i++)
        if (p->wd[i].id == id)
            return &p->wd[i];
    return NULL;
}

Panel *panel_from_win(short w)
{
    Panel *p;

    if (w <= 0)
        return NULL;
    for (p = plist; p; p = p->next)
        if (p->win == w)
            return p;
    return NULL;
}

static void panel_origin(Panel *p, short *x, short *y)
{
    GRECT r;

    wind_get_grect(p->win, WF_WORKXYWH, &r);
    *x = r.g_x;
    *y = r.g_y;
}

#define SLIDER_VALW (5 * g_cw)

static void draw_one(Panel *p, Widget *w, short ox, short oy)
{
    short x = ox + w->x, y = oy + w->y;
    char buf[16];

    switch (w->type) {
    case WT_LABEL:
        ui_text(x, y + (w->h - g_ch) / 2, w->label,
                w->disabled ? UI_DGREY : UI_BLACK);
        break;
    case WT_BUTTON:
    case WT_RADIO:
    case WT_CHECK: {
        int sel = w->val != 0;
        int pen = w->disabled ? UI_DGREY : sel ? UI_WHITE : UI_BLACK;
        ui_box(x, y, w->w, w->h, sel ? UI_BLACK : UI_WHITE, 1);
        if (w->icon)
            ui_icon(x + (w->w - 16) / 2, y + (w->h - ui_icon_h()) / 2, w->icon, pen);
        else
            ui_text_centre(x, y, w->w, w->h, w->label, pen);
        break;
    }
    case WT_SLIDER: {
        short tw = w->w - SLIDER_VALW, kw = g_cw, kx;
        long range = w->max - w->min;
        ui_box(x, y, tw, w->h, UI_WHITE, 1);
        kx = x + (short)(range ? (long)(w->val - w->min) * (tw - kw) / range : 0);
        ui_box(kx, y, kw, w->h, UI_BLACK, 0);
        sprintf(buf, "%d", w->val);
        ui_text(x + tw + 4, y + (w->h - g_ch) / 2, buf, UI_BLACK);
        break;
    }
    case WT_EDIT: {
        int len = w->text ? (int)strlen(w->text) : 0;
        int vis = (w->w - 8) / g_cw, start = len > vis ? len - vis : 0;
        ui_box(x, y, w->w, w->h, UI_WHITE, 1);
        if (w->text)
            ui_text(x + 3, y + (w->h - g_ch) / 2, w->text + start, UI_BLACK);
        if (p->focus == (int)(w - p->wd)) {
            short cx = x + 3 + (len - start) * g_cw, pl[4];
            vsl_color(g_vh, g_ui[UI_BLACK]);
            pl[0] = cx; pl[1] = y + 2; pl[2] = cx; pl[3] = y + w->h - 3;
            v_pline(g_vh, 2, pl);
        }
        break;
    }
    case WT_PROGRESS: {
        long fill = (long)(w->w - 4) * w->val / 1000;
        ui_box(x, y, w->w, w->h, UI_WHITE, 1);
        if (fill > 0)
            ui_box(x + 2, y + 2, (short)fill, w->h - 4, UI_BLACK, 0);
        break;
    }
    case WT_CUSTOM:
        if (p->draw)
            p->draw(p, w, x, y);
        break;
    }
}

void panel_redraw(Panel *p, const GRECT *area)
{
    GRECT r, a, wk;
    short pxy[4];
    int i;

    if (p->win <= 0)
        return;
    wind_get_grect(p->win, WF_WORKXYWH, &wk);
    a = *area;
    if (!rc_intersect(&g_desk, &a) || !rc_intersect(&wk, &a))
        return;
    wind_update(BEG_UPDATE);
    graf_mouse(M_OFF, NULL);
    wind_get_grect(p->win, WF_FIRSTXYWH, &r);
    while (r.g_w > 0 && r.g_h > 0) {
        if (rc_intersect(&a, &r)) {
            g_clip = r;
            pxy[0] = r.g_x; pxy[1] = r.g_y;
            pxy[2] = r.g_x + r.g_w - 1; pxy[3] = r.g_y + r.g_h - 1;
            vs_clip(g_vh, 1, pxy);
            if (p->iconified) {
                ui_box(wk.g_x, wk.g_y, wk.g_w, wk.g_h, UI_WHITE, 0);
                ui_text(wk.g_x + 2, wk.g_y + 2, p->title, UI_BLACK);
            } else {
                ui_box(wk.g_x, wk.g_y, wk.g_w, wk.g_h, UI_LGREY, 0);
                for (i = 0; i < p->nwd; i++)
                    draw_one(p, &p->wd[i], wk.g_x, wk.g_y);
            }
        }
        wind_get_grect(p->win, WF_NEXTXYWH, &r);
    }
    vs_clip(g_vh, 0, pxy);
    graf_mouse(M_ON, NULL);
    wind_update(END_UPDATE);
}

void panel_redraw_full(Panel *p)
{
    if (p->win > 0)
        panel_redraw(p, &g_desk);
}

void panel_draw_widget(Panel *p, Widget *w)
{
    GRECT a;
    short ox, oy;

    if (p->win <= 0 || p->iconified)
        return;
    panel_origin(p, &ox, &oy);
    a.g_x = ox + w->x;
    a.g_y = oy + w->y;
    a.g_w = w->w;
    a.g_h = w->h;
    panel_redraw(p, &a);
}

void panels_redraw_all(void)
{
    Panel *p;

    for (p = plist; p; p = p->next)
        panel_redraw_full(p);
}

int panel_open(Panel *p)
{
    GRECT o, wk;
    short kind = NAME | CLOSER | MOVER;

    if (g_iconify_ok)
        kind |= SMALLER;
    if (p->win > 0) {
        wind_set(p->win, WF_TOP, 0, 0, 0, 0);
        return 1;
    }
    if (!p->placed) {
        p->px = g_desk.g_x + (g_desk.g_w - p->w) / 2;
        p->py = g_desk.g_y + (g_desk.g_h - p->h) / 2;
        p->placed = 1;
    }
    wk.g_x = p->px; wk.g_y = p->py; wk.g_w = p->w; wk.g_h = p->h;
    wind_calc_grect(WC_BORDER, kind, &wk, &o);
    if (o.g_x + o.g_w > g_desk.g_x + g_desk.g_w)
        o.g_x = g_desk.g_x + g_desk.g_w - o.g_w;
    if (o.g_y + o.g_h > g_desk.g_y + g_desk.g_h)
        o.g_y = g_desk.g_y + g_desk.g_h - o.g_h;
    if (o.g_x < g_desk.g_x) o.g_x = g_desk.g_x;
    if (o.g_y < g_desk.g_y) o.g_y = g_desk.g_y;
    p->win = wind_create_grect(kind, &o);
    if (p->win <= 0) {
        p->win = 0;
        return 0;
    }
    p->kind = kind;
    p->iconified = 0;
    if (p->focus == 0 && (p->nwd == 0 || p->wd[0].type != WT_EDIT))
        p->focus = -1;
    wind_set_str(p->win, WF_NAME, p->title);
    wind_set(p->win, WF_BEVENT, 1, 0, 0, 0);   /* clicks without topping */
    p->next = plist;
    plist = p;
    wind_open_grect(p->win, &o);
    return 1;
}

void panel_close(Panel *p)
{
    Panel **pp;
    GRECT wk;

    if (p->win > 0) {
        if (!p->iconified) {
            wind_get_grect(p->win, WF_WORKXYWH, &wk);
            p->px = wk.g_x;
            p->py = wk.g_y;
        }
        wind_close(p->win);
        wind_delete(p->win);
        p->win = 0;
    }
    for (pp = &plist; *pp; pp = &(*pp)->next)
        if (*pp == p) {
            *pp = p->next;
            break;
        }
    if (p->transient)
        free(p);
}

void panel_close_event(Panel *p)
{
    if (p->event)
        p->event(p, NULL, PE_CLOSE, 0, 0, 0);
    else
        panel_close(p);
}

void panels_close_all(void)
{
    while (plist)
        panel_close(plist);
}

void panel_moved(Panel *p, const GRECT *r)
{
    GRECT wk;

    wind_set_grect(p->win, WF_CURRXYWH, r);
    if (!p->iconified) {
        wind_get_grect(p->win, WF_WORKXYWH, &wk);
        p->px = wk.g_x;
        p->py = wk.g_y;
    }
}

static int in_widget(Widget *w, short x, short y)
{
    return x >= w->x && y >= w->y && x < w->x + w->w && y < w->y + w->h;
}

void panel_click(Panel *p, short mx, short my, short mb, short clicks)
{
    short ox, oy, nmx, nmy, nmb, ks;
    int i, inside;
    Widget *w = NULL;

    (void)clicks;
    if (p->iconified || p->win <= 0)
        return;
    panel_origin(p, &ox, &oy);
    for (i = 0; i < p->nwd; i++) {
        Widget *c = &p->wd[i];
        if (c->type == WT_LABEL || c->type == WT_PROGRESS || c->disabled)
            continue;
        if (in_widget(c, mx - ox, my - oy)) {
            w = c;
            break;
        }
    }
    if (!w)
        return;

    switch (w->type) {
    case WT_BUTTON:
        w->val = 1;
        panel_draw_widget(p, w);
        inside = 1;
        wind_update(BEG_MCTRL);
        do {
            int in;
            graf_mkstate(&nmx, &nmy, &nmb, &ks);
            in = in_widget(w, nmx - ox, nmy - oy);
            if (in != inside) {
                inside = in;
                w->val = in;
                panel_draw_widget(p, w);
            }
            if (nmb)
                evnt_timer(10L);
        } while (nmb);
        wind_update(END_MCTRL);
        w->val = 0;
        panel_draw_widget(p, w);
        if (inside && p->event)
            p->event(p, w, PE_CLICK, mx, my, mb);
        return;

    case WT_RADIO:
        for (i = 0; i < p->nwd; i++) {
            Widget *c = &p->wd[i];
            if (c->type == WT_RADIO && c->group == w->group) {
                int nv = (c == w);
                if (c->val != nv) {
                    c->val = nv;
                    panel_draw_widget(p, c);
                }
            }
        }
        if (p->event)
            p->event(p, w, PE_CLICK, mx, my, mb);
        return;

    case WT_CHECK:
        w->val = !w->val;
        panel_draw_widget(p, w);
        if (p->event)
            p->event(p, w, PE_CLICK, mx, my, mb);
        return;

    case WT_SLIDER: {
        short tw = w->w - SLIDER_VALW, kw = g_cw;
        long range = w->max - w->min;
        if (mx - ox - w->x >= tw || tw <= kw)
            return;
        wind_update(BEG_MCTRL);
        do {
            int nv;
            graf_mkstate(&nmx, &nmy, &nmb, &ks);
            nv = w->min + (int)((long)(nmx - ox - w->x - kw / 2) * range / (tw - kw));
            if (nv < w->min) nv = w->min;
            if (nv > w->max) nv = w->max;
            if (nv != w->val) {
                w->val = nv;
                panel_draw_widget(p, w);
                if (p->event)
                    p->event(p, w, PE_CHANGE, nmx, nmy, nmb);
            } else if (nmb)
                evnt_timer(10L);
        } while (nmb);
        wind_update(END_MCTRL);
        if (p->event)
            p->event(p, w, PE_RELEASE, mx, my, mb);
        return;
    }

    case WT_EDIT: {
        int old = p->focus;
        p->focus = (int)(w - p->wd);
        if (old >= 0 && old < p->nwd && old != p->focus)
            panel_draw_widget(p, &p->wd[old]);
        panel_draw_widget(p, w);
        return;
    }

    case WT_CUSTOM:
        if (p->event)
            p->event(p, w, PE_CLICK, mx, my, mb);
        return;
    }
}

int panel_key(Panel *p, short key)
{
    Widget *w;
    int a = key & 0xff, len, i;

    if (p->focus < 0 || p->focus >= p->nwd || p->iconified)
        return 0;
    w = &p->wd[p->focus];
    if (w->type != WT_EDIT || !w->text)
        return 0;
    len = (int)strlen(w->text);
    if (a == 13) {
        if (p->event)
            p->event(p, w, PE_ENTER, 0, 0, 0);
        return 1;
    }
    if (a == 9) {                       /* tab to the next edit field */
        for (i = 1; i <= p->nwd; i++) {
            int k = (p->focus + i) % p->nwd;
            if (p->wd[k].type == WT_EDIT) {
                int old = p->focus;
                p->focus = k;
                panel_draw_widget(p, &p->wd[old]);
                panel_draw_widget(p, &p->wd[k]);
                break;
            }
        }
        return 1;
    }
    if (a == 8) {
        if (len)
            w->text[len - 1] = 0;
    } else if (a == 27) {
        w->text[0] = 0;
    } else if ((a >= 32 && a != 127) && len < w->textmax) {
        w->text[len] = (char)a;
        w->text[len + 1] = 0;
    } else
        return a != 0;
    panel_draw_widget(p, w);
    if (p->event)
        p->event(p, w, PE_CHANGE, 0, 0, 0);
    return 1;
}

/* ======================= progress ======================= */

static Panel prog;
static int prog_cancel, prog_shown, prog_depth;
static clock_t prog_t0, prog_t;
static char prog_text[48];

static void prog_event(Panel *p, Widget *w, int ev, short mx, short my, short mb)
{
    (void)p; (void)mx; (void)my; (void)mb;
    if (ev == PE_CLOSE || (ev == PE_CLICK && w && w->id == 2))
        prog_cancel = 1;
}

void progress_begin(const char *what)
{
    if (prog_depth++ == 0) {
        strncpy(prog_text, what, sizeof prog_text - 1);
        prog_text[sizeof prog_text - 1] = 0;
        prog_cancel = 0;
        prog_shown = 0;
        prog_t0 = prog_t = clock();
    }
    g_busy++;
    mouse_sync();
}

void progress_end(void)
{
    if (prog_depth > 0 && --prog_depth == 0 && prog_shown) {
        panel_close(&prog);
        prog_shown = 0;
    }
    if (g_busy > 0)
        g_busy--;
    mouse_sync();
}

void progress_cancel(void)
{
    prog_cancel = 1;
}

static void prog_build(void)
{
    short bh = g_ch + 6, w = 30 * g_cw;
    Widget *b;

    memset(&prog, 0, sizeof prog);
    strcpy(prog.title, " FPaint ");
    pw_add(&prog, WT_LABEL, 1, 8, 8, w - 16, g_ch, prog_text);
    pw_add(&prog, WT_PROGRESS, 3, 8, 12 + g_ch, w - 16, g_ch + 4, NULL);
    b = pw_add(&prog, WT_BUTTON, 2, (w - 10 * g_cw) / 2, 20 + 2 * g_ch,
               10 * g_cw, bh, "Cancel");
    prog.w = w;
    prog.h = b->y + bh + 8;
    prog.focus = -1;
    prog.event = prog_event;
}

/* Returns 0 if the user pressed Cancel. Keeps other windows redrawn. */
int progress(long done, long total)
{
    clock_t t = clock();
    Widget *w;

    if (prog_cancel)
        return 0;
    if (t - prog_t < CLOCKS_PER_SEC / 6)
        return 1;
    prog_t = t;
    if (!prog_shown && t - prog_t0 > CLOCKS_PER_SEC / 3) {
        prog_build();
        if (panel_open(&prog))
            prog_shown = 1;
    }
    if (prog_shown && (w = pw_find(&prog, 3)) != NULL) {
        long v = 0;
        if (total > 0)
            v = total > 2000000L ? done / (total / 1000) : done * 1000 / total;
        if (v > 1000) v = 1000;
        if (v < 0) v = 0;
        if (v != w->val) {
            w->val = (int)v;
            panel_draw_widget(&prog, w);
        }
    }
    gui_pump();
    return !prog_cancel;
}

void gui_pump(void)
{
    short msg[8], mx, my, mb, ks, key, clicks, ev;
    int guard = 0;

    do {
        ev = evnt_multi(MU_MESAG | MU_BUTTON | MU_TIMER, 1, 1, 1,
                        0, 0, 0, 0, 0, 0, 0, 0, 0, 0,
                        msg, 0L, &mx, &my, &mb, &ks, &key, &clicks);
        if (ev & MU_MESAG)
            handle_message(msg, 1);
        if (ev & MU_BUTTON) {
            Panel *p = panel_from_win(wind_find(mx, my));
            if (p == &prog)
                panel_click(p, mx, my, mb, clicks);
        }
    } while ((ev & (MU_MESAG | MU_BUTTON)) && ++guard < 16);
    mouse_sync();
}

/* ======================= messages and questions ======================= */

static Panel *build_text_panel(const char *text, short *ybottom)
{
    Panel *p = calloc(1, sizeof(Panel));
    char buf[256], *s, *e;
    short y = 8, maxw = 0;

    if (!p)
        return NULL;
    p->transient = 1;
    p->focus = -1;
    strcpy(p->title, " FPaint ");
    strncpy(buf, text, 255);
    buf[255] = 0;
    for (s = buf; s; s = e) {
        short lw;
        e = strchr(s, '|');
        if (e)
            *e++ = 0;
        lw = (short)strlen(s) * g_cw;
        if (lw > maxw)
            maxw = lw;
        pw_add(p, WT_LABEL, 0, 12, y, lw, g_ch, s);
        y += g_ch + 2;
    }
    p->w = maxw + 24;
    *ybottom = y + 8;
    return p;
}

static void msg_event(Panel *p, Widget *w, int ev, short mx, short my, short mb)
{
    (void)w; (void)mx; (void)my; (void)mb;
    if (ev == PE_CLOSE || ev == PE_CLICK)
        panel_close(p);
}

void msg_show(const char *fmt, ...)
{
    char buf[256];
    va_list ap;
    Panel *p;
    short y, bw = 8 * g_cw, bh = g_ch + 6;

    va_start(ap, fmt);
    vsprintf(buf, fmt, ap);
    va_end(ap);
    p = build_text_panel(buf, &y);
    if (!p) {
        form_alert(1, "[1][Out of memory.][ OK ]");
        return;
    }
    if (p->w < bw + 24)
        p->w = bw + 24;
    pw_add(p, WT_BUTTON, 1, (p->w - bw) / 2, y, bw, bh, "OK");
    p->h = y + bh + 8;
    p->event = msg_event;
    if (!panel_open(p)) {
        free(p);
        form_alert(1, "[1][FPaint has run out|of windows.][ OK ]");
    }
}

typedef struct { void (*cb)(int, void *); void *ud; } AskData;
static Panel *ask_panel;

static void ask_event(Panel *p, Widget *w, int ev, short mx, short my, short mb)
{
    AskData a;
    int choice;

    (void)mx; (void)my; (void)mb;
    if (ev != PE_CLICK && ev != PE_CLOSE)
        return;
    choice = (ev == PE_CLICK && w) ? w->id : 0;
    a = *(AskData *)p->user;
    free(p->user);
    ask_panel = NULL;
    panel_close(p);
    if (a.cb)
        a.cb(choice, a.ud);
}

int ask_show(const char *text, const char *b1, const char *b2,
             const char *b3, void (*cb)(int, void *), void *ud)
{
    Panel *p;
    AskData *a;
    short y, bw = 9 * g_cw, bh = g_ch + 6, nb = b3 ? 3 : b2 ? 2 : 1, tw, x;

    if (ask_panel) {
        wind_set(ask_panel->win, WF_TOP, 0, 0, 0, 0);
        return 0;
    }
    p = build_text_panel(text, &y);
    a = malloc(sizeof(AskData));
    if (!p || !a) {
        free(p);
        free(a);
        return 0;
    }
    a->cb = cb;
    a->ud = ud;
    p->user = a;
    tw = nb * bw + (nb - 1) * 8;
    if (p->w < tw + 24)
        p->w = tw + 24;
    x = (p->w - tw) / 2;
    pw_add(p, WT_BUTTON, 1, x, y, bw, bh, b1);
    if (b2)
        pw_add(p, WT_BUTTON, 2, x + bw + 8, y, bw, bh, b2);
    if (b3)
        pw_add(p, WT_BUTTON, 3, x + 2 * (bw + 8), y, bw, bh, b3);
    p->h = y + bh + 8;
    p->event = ask_event;
    if (!panel_open(p)) {
        free(a);
        free(p);
        return 0;
    }
    ask_panel = p;
    return 1;
}
