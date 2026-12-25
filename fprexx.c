/*
 * Copyright (c) 2026 Frank Bullen
 * SPDX-License-Identifier: MIT
 * See LICENSE for the full licence text.
 */
/*
 * fprexx.c - FPaint's STREX port, FPAINT.1
 *
 * STREX is the Atari's ARexx.  Scripts make and open pictures, draw in
 * them (pixels, lines, boxes, circles) and save them as IFF, PNG or IMG,
 * e.g. a spirograph worked out in REXX and plotted a pixel at a time,
 * then put into an EdWord document.  Drawing commands work on "the
 * script's picture": the one NEW or OPEN made last, else the active one.
 * Coordinates are pixels from the top left corner; points outside the
 * picture are left out.  Each drawing command is drawn on the screen at
 * once, unless UPDATE OFF holds that back until UPDATE ON.  TEXT writes
 * with FPaint's own text tool (the Text window's GDOS font and size, set
 * with FONT and FONTSIZE), e.g. a watermark on a picture from FView.
 *
 * Optional at run time: without MiNT, MagiC or Geneva (STREX's REXXD)
 * there is no port.
 */
#include "fpaint.h"
#include "rexxst.h"

static RxsPort *fp_port;
static Doc *cur;
static int pen = 1, update = 1;

static Doc *target(void)
{
    if (cur && doc_valid(cur)) return cur;
    cur = g_active && doc_valid(g_active) ? g_active : g_docs;
    return cur;
}

static char *word(char **p)
{
    char *s = *p, *w;
    while (*s == ' ' || *s == '\t' || *s == ',') s++;
    if (!*s) { *p = s; return NULL; }
    if (*s == '"' || *s == '\'') {
        char q = *s++;
        w = s;
        while (*s && *s != q) s++;
    } else {
        w = s;
        while (*s && *s != ' ' && *s != '\t' && *s != ',') s++;
    }
    if (*s) *s++ = 0;
    *p = s;
    return w;
}

static void upper(char *s) { for (; *s; s++) if (*s >= 'a' && *s <= 'z') *s -= 32; }

/* the next whole number (REXX may hand over "12.0" or "-3"); 0 if none */
static int num(char **p, long *v)
{
    char *w = word(p), *s;
    long n = 0;
    int neg = 0;
    if (!w) return 0;
    s = w;
    if (*s == '-') { neg = 1; s++; } else if (*s == '+') s++;
    if (*s < '0' || *s > '9') return 0;
    while (*s >= '0' && *s <= '9') { n = n * 10 + (*s++ - '0'); if (n > 1000000L) return 0; }
    if (*s == '.') {                    /* rounded */
        s++;
        if (*s >= '5' && *s <= '9') n++;
        while (*s >= '0' && *s <= '9') s++;
    }
    if (*s) return 0;
    *v = neg ? -n : n;
    return 1;
}

/* the rest of the line, unquoted */
static char *rest(char *p)
{
    char *e;
    while (*p == ' ' || *p == '\t') p++;
    if (*p == '"' || *p == '\'') {
        char q = *p++;
        e = strchr(p, q);
        if (e) *e = 0;
    }
    return p;
}

/* s as a mask in the Text window's font and size, by FPaint's text tool;
 * the user's own text is put back */
static Brush *text_mask(Doc *d, const char *s)
{
    char keep[sizeof g_text];
    Brush *b;
    if (!*s || strlen(s) >= sizeof g_text) return NULL;
    strcpy(keep, g_text);
    strcpy(g_text, s);
    g_text_dirty = 1;
    b = text_brush(d);
    strcpy(g_text, keep);
    g_text_dirty = 1;                   /* the panel's text made again when used */
    return b;
}

static void dirty(Doc *d)
{
    if (!d->dirty) doc_set_dirty(d, 1);
}

static void put(Doc *d, long x, long y)
{
    if (x < 0 || y < 0 || x >= d->img.w || y >= d->img.h) return;
    d->img.pix[y * (long)d->img.w + x] = (unsigned char)pen;
}

static void touch(Doc *d, long x0, long y0, long x1, long y1)
{
    if (x0 > x1) { long t = x0; x0 = x1; x1 = t; }
    if (y0 > y1) { long t = y0; y0 = y1; y1 = t; }
    if (x1 < 0 || y1 < 0 || x0 >= d->img.w || y0 >= d->img.h) return;
    doc_touch(d, (int)x0, (int)y0, (int)x1, (int)y1);
}

static void line(Doc *d, long x0, long y0, long x1, long y1)
{
    long dx = x1 > x0 ? x1 - x0 : x0 - x1, dy = y1 > y0 ? y0 - y1 : y1 - y0;
    long sx = x0 < x1 ? 1 : -1, sy = y0 < y1 ? 1 : -1, e = dx + dy, e2;
    touch(d, x0, y0, x1, y1);
    for (;;) {                          /* Bresenham */
        put(d, x0, y0);
        if (x0 == x1 && y0 == y1) break;
        e2 = 2 * e;
        if (e2 >= dy) { e += dy; x0 += sx; }
        if (e2 <= dx) { e += dx; y0 += sy; }
    }
}

static void hspan(Doc *d, long x0, long x1, long y)
{
    for (; x0 <= x1; x0++) put(d, x0, y);
}

static void circle(Doc *d, long cx, long cy, long r, int fill)
{
    long x = r, y = 0, e = 1 - r;
    touch(d, cx - r, cy - r, cx + r, cy + r);
    while (x >= y) {                    /* midpoint, eight ways */
        if (fill) {
            hspan(d, cx - x, cx + x, cy + y); hspan(d, cx - x, cx + x, cy - y);
            hspan(d, cx - y, cx + y, cy + x); hspan(d, cx - y, cx + y, cy - x);
        } else {
            put(d, cx + x, cy + y); put(d, cx - x, cy + y); put(d, cx + x, cy - y); put(d, cx - x, cy - y);
            put(d, cx + y, cy + x); put(d, cx - y, cy + x); put(d, cx + y, cy - x); put(d, cx - y, cy - x);
        }
        y++;
        if (e < 0) e += 2 * y + 1;
        else { x--; e += 2 * (y - x) + 1; }
    }
}

static void shown(Doc *d)
{
    dirty(d);
    if (update) doc_flush(d);
}

static long fp_command(void *user, char *line_, RxsResult *res)
{
    char *p = line_, *cmd = word(&p), *arg, buf[300], err[128];
    long a, b, c, e;
    Doc *d;
    int i;
    (void)user;
    if (!cmd) return RXS_RC_WARN;
    upper(cmd);

    if (!strcmp(cmd, "VERSION")) { rxs_set_result(res, "FPaint " FP_VERSION, -1); return 0; }
    if (!strcmp(cmd, "QUIT")) {
        arg = word(&p);
        if (arg) { upper(arg); if (!strcmp(arg, "FORCE")) for (d = g_docs; d; d = d->next) d->dirty = 0; }
        try_quit();
        return g_quit ? 0 : RXS_RC_WARN;
    }
    if (!strcmp(cmd, "NEW")) {          /* NEW width height [colours] */
        if (!num(&p, &a) || !num(&p, &b)) return RXS_RC_ERROR;
        if (!num(&p, &c)) c = 16;
        if (a < 1 || b < 1 || a > MAXDIM || b > MAXDIM || c < 2 || c > 256) return RXS_RC_ERROR;
        d = doc_new((int)a, (int)b, (int)c);
        if (!d) return RXS_RC_ERROR;
        cur = d;
        if (pen >= c) pen = 1;
        sprintf(buf, "%d %d %d", d->img.w, d->img.h, d->img.ncol);
        rxs_set_result(res, buf, -1);
        return 0;
    }
    if (!strcmp(cmd, "OPEN")) {         /* IFF, PNG or IMG */
        Image im;
        arg = word(&p);
        if (!arg) return RXS_RC_ERROR;
        if (!image_load(arg, &im, err)) return RXS_RC_ERROR;
        d = doc_create(&im);
        if (!d) { image_free(&im); return RXS_RC_ERROR; }
        strncpy(d->path, arg, sizeof d->path - 1);
        if (!doc_open_window(d)) { doc_destroy(d); return RXS_RC_ERROR; }
        cur = d;
        sprintf(buf, "%d %d %d", d->img.w, d->img.h, d->img.ncol);
        rxs_set_result(res, buf, -1);
        return 0;
    }
    if (!(d = target())) return RXS_RC_WARN;
    if (!strcmp(cmd, "INFO")) {
        sprintf(buf, "%d %d %d", d->img.w, d->img.h, d->img.ncol);
        rxs_set_result(res, buf, -1);
        return 0;
    }
    if (!strcmp(cmd, "SAVE")) {         /* SAVE [file]: .IFF, .PNG or .IMG */
        arg = word(&p);
        if (!arg) arg = d->path;
        if (!arg[0]) return RXS_RC_ERROR;
        strncpy(buf, arg, sizeof buf - 1);
        buf[sizeof buf - 1] = 0;
        graf_mouse(MF_BUSY, NULL);
        i = image_save(buf, &d->img, err);
        graf_mouse(MF_ARROW, NULL);
        if (!i) return RXS_RC_ERROR;
        desk_refresh(buf);
        strncpy(d->path, buf, sizeof d->path - 1);
        doc_set_dirty(d, 0);
        doc_settitle(d);
        rxs_set_result(res, buf, -1);
        return 0;
    }
    if (!strcmp(cmd, "CLOSE")) {
        arg = word(&p);
        if (arg) { upper(arg); if (!strcmp(arg, "FORCE")) d->dirty = 0; }
        doc_close_request(d);
        cur = NULL;
        return 0;
    }
    if (!strcmp(cmd, "ACTIVATE")) { if (d->win > 0) wind_set(d->win, WF_TOP, 0, 0, 0, 0); return 0; }
    if (!strcmp(cmd, "PEN")) {          /* PEN n: the colour drawing uses; RESULT the old one */
        sprintf(buf, "%d", pen);
        if (num(&p, &a)) {
            if (a < 0 || a >= d->img.ncol) return RXS_RC_ERROR;
            pen = (int)a;
        }
        rxs_set_result(res, buf, -1);
        return 0;
    }
    if (!strcmp(cmd, "RGB")) {          /* RGB n r g b (0-255) */
        long r, g, bl;
        if (!num(&p, &a) || !num(&p, &r) || !num(&p, &g) || !num(&p, &bl)) return RXS_RC_ERROR;
        if (a < 0 || a > 255 || r < 0 || r > 255 || g < 0 || g > 255 || bl < 0 || bl > 255) return RXS_RC_ERROR;
        d->img.pal[a].r = (unsigned char)r;
        d->img.pal[a].g = (unsigned char)g;
        d->img.pal[a].b = (unsigned char)bl;
        if (a >= d->img.ncol) d->img.ncol = (int)a + 1;
        dirty(d);
        doc_palette_changed(d);
        return 0;
    }
    if (!strcmp(cmd, "NEAREST")) {      /* NEAREST r g b: the closest colour; RESULT its number */
        long r, g, bl;
        if (!num(&p, &r) || !num(&p, &g) || !num(&p, &bl)) return RXS_RC_ERROR;
        sprintf(buf, "%d", nearest(d->img.pal, d->img.ncol, (int)r, (int)g, (int)bl));
        rxs_set_result(res, buf, -1);
        return 0;
    }
    if (!strcmp(cmd, "FONT")) {         /* FONT [name | number]: the Text window's font */
        fonts_ensure();
        arg = rest(p);
        if (*arg) {
            int k = -1;
            if (*arg >= '0' && *arg <= '9') k = atoi(arg) - 1;
            else
                for (i = 0; i < g_nfonts && k < 0; i++) {
                    const char *a = arg, *b = g_fonts[i].name;
                    while (*a && *b && ((*a ^ *b) & ~0x20) == 0) { a++; b++; }
                    if (!*a) k = i;     /* the first whose name starts so */
                }
            if (k < 0 || k >= g_nfonts) return RXS_RC_ERROR;
            g_font_sel = k;
            g_text_dirty = 1;
            text_panel_refresh();
        }
        rxs_set_result(res, g_fonts[g_font_sel].name, -1);
        return 0;
    }
    if (!strcmp(cmd, "FONTSIZE")) {     /* FONTSIZE [points] */
        if (num(&p, &a)) {
            if (a < 4 || a > 200) return RXS_RC_ERROR;
            g_font_size = (int)a;
            g_text_dirty = 1;
            text_panel_refresh();
        }
        sprintf(buf, "%d", g_font_size);
        rxs_set_result(res, buf, -1);
        return 0;
    }
    if (!strcmp(cmd, "TEXTSIZE")) {     /* TEXTSIZE text: RESULT "width height" in pixels */
        Brush *b = text_mask(d, rest(p));
        if (!b) return RXS_RC_ERROR;
        sprintf(buf, "%d %d", b->w, b->h);
        rxs_set_result(res, buf, -1);
        return 0;
    }
    if (!strcmp(cmd, "TEXT")) {         /* TEXT x y [STIPPLE] text: in the pen's colour */
        Brush *b;
        long b_;
        int stipple = 0, bx, by;
        if (!num(&p, &a) || !num(&p, &b_)) return RXS_RC_ERROR;
        while (*p == ' ' || *p == '\t') p++;
        /* STIPPLE: every other pixel, so the picture shows through */
        if ((p[0] & ~0x20) == 'S' && (p[1] & ~0x20) == 'T' && (p[2] & ~0x20) == 'I' &&
            (p[3] & ~0x20) == 'P' && (p[4] & ~0x20) == 'P' && (p[5] & ~0x20) == 'L' &&
            (p[6] & ~0x20) == 'E' && (p[7] == ' ' || p[7] == '\t')) {
            stipple = 1;
            p += 7;
        }
        b = text_mask(d, rest(p));
        if (!b) return RXS_RC_ERROR;
        for (by = 0; by < b->h; by++)
            for (bx = 0; bx < b->w; bx++)
                if (b->mask[(long)by * b->w + bx] && (!stipple || ((a + bx + b_ + by) & 1) == 0))
                    put(d, a + bx, b_ + by);
        touch(d, a, b_, a + b->w - 1, b_ + b->h - 1);
        shown(d);
        return 0;
    }
    if (!strcmp(cmd, "UPDATE")) {       /* UPDATE ON | OFF: draw on the screen at once? */
        arg = word(&p);
        if (!arg) return RXS_RC_ERROR;
        upper(arg);
        update = strcmp(arg, "OFF") != 0;
        if (update) doc_flush(d);
        return 0;
    }
    if (!strcmp(cmd, "SNAPSHOT")) { doc_snapshot(d); return 0; }  /* what UNDO goes back to */
    if (!strcmp(cmd, "UNDO")) { doc_undo(d); return 0; }
    if (!strcmp(cmd, "CLEAR")) {        /* CLEAR [colour] */
        if (!num(&p, &a)) a = 0;
        if (a < 0 || a >= d->img.ncol) return RXS_RC_ERROR;
        memset(d->img.pix, (int)a, (size_t)d->img.w * d->img.h);
        doc_touch(d, 0, 0, d->img.w - 1, d->img.h - 1);
        shown(d);
        return 0;
    }
    if (!strcmp(cmd, "PLOT")) {         /* PLOT x y [x y ...] */
        int n = 0;
        while (num(&p, &a)) {
            if (!num(&p, &b)) return RXS_RC_ERROR;
            put(d, a, b);
            touch(d, a, b, a, b);
            n++;
        }
        if (!n) return RXS_RC_ERROR;
        shown(d);
        return 0;
    }
    if (!strcmp(cmd, "LINE")) {         /* LINE x1 y1 x2 y2 [x3 y3 ...]: joined */
        if (!num(&p, &a) || !num(&p, &b) || !num(&p, &c) || !num(&p, &e)) return RXS_RC_ERROR;
        for (;;) {
            long nx, ny;
            line(d, a, b, c, e);
            if (!num(&p, &nx)) break;
            if (!num(&p, &ny)) return RXS_RC_ERROR;
            a = c; b = e; c = nx; e = ny;
        }
        shown(d);
        return 0;
    }
    if (!strcmp(cmd, "BOX")) {          /* BOX x1 y1 x2 y2 [FILL] */
        long y;
        if (!num(&p, &a) || !num(&p, &b) || !num(&p, &c) || !num(&p, &e)) return RXS_RC_ERROR;
        arg = word(&p);
        if (arg) upper(arg);
        if (a > c) { long t = a; a = c; c = t; }
        if (b > e) { long t = b; b = e; e = t; }
        if (arg && !strcmp(arg, "FILL")) {
            for (y = b; y <= e; y++) hspan(d, a, c, y);
            touch(d, a, b, c, e);
        } else {
            line(d, a, b, c, b); line(d, c, b, c, e); line(d, c, e, a, e); line(d, a, e, a, b);
        }
        shown(d);
        return 0;
    }
    if (!strcmp(cmd, "CIRCLE")) {       /* CIRCLE x y radius [FILL] */
        if (!num(&p, &a) || !num(&p, &b) || !num(&p, &c) || c < 0) return RXS_RC_ERROR;
        arg = word(&p);
        if (arg) upper(arg);
        circle(d, a, b, c, arg && !strcmp(arg, "FILL"));
        shown(d);
        return 0;
    }
    return RXS_RC_FATAL;
}

void fp_rexx_open(void)
{
    fp_port = rxs_open("FPAINT", g_apid, fp_command, NULL);
}

void fp_rexx_close(void)
{
    rxs_close(fp_port);
    fp_port = NULL;
}

/* every AES message comes here first; busy: kept for the event loop */
int fp_rexx_message(short *msg, int busy)
{
    if (!fp_port) return 0;
    return busy ? rxs_message_later(fp_port, msg) : rxs_message(fp_port, msg);
}

int  fp_rexx_pending(void) { return rxs_pending(fp_port); }
void fp_rexx_idle(void) { rxs_idle(fp_port); }
