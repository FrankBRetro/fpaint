/*
 * Copyright (c) 2026 Frank Bullen
 * SPDX-License-Identifier: MIT
 * See LICENSE for the full licence text.
 */
/*
 * FPaint - a GEM paint program for Atari TOS, MultiTOS and MiNT
 *
 * Works in any resolution and colour depth: planar ST/TT/Falcon modes,
 * packed 8-bit graphics cards and 15/16/24/32-bit true colour.
 */
#ifndef FPAINT_H
#define FPAINT_H

#include <gem.h>
#include <gemx.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>

#define FP_NAME     "FPaint"
#define FP_VERSION  "0.3"
#define MAXDIM      4096

/* ---- constants older headers may lack ---- */
#ifndef GDOS_NONE
#define GDOS_NONE   (-2L)
#endif
#ifndef K_CTRL
#define K_CTRL      0x0004
#endif
#ifndef K_LSHIFT
#define K_LSHIFT    0x0002
#endif
#ifndef K_RSHIFT
#define K_RSHIFT    0x0001
#endif
#ifndef WM_NEWTOP
#define WM_NEWTOP   29
#endif
#ifndef WM_UNTOPPED
#define WM_UNTOPPED 30
#endif
#ifndef WM_ONTOP
#define WM_ONTOP    31
#endif
#ifndef WM_BOTTOMED
#define WM_BOTTOMED 33
#endif
#ifndef WM_ICONIFY
#define WM_ICONIFY  34
#endif
#ifndef WM_UNICONIFY
#define WM_UNICONIFY 35
#endif
#ifndef WM_ALLICONIFY
#define WM_ALLICONIFY 36
#endif
#ifndef AP_TERM
#define AP_TERM     50
#endif
#ifndef WF_BEVENT
#define WF_BEVENT   24
#endif
#ifndef WF_BOTTOM
#define WF_BOTTOM   25
#endif
#ifndef WF_ICONIFY
#define WF_ICONIFY  26
#endif
#ifndef WF_UNICONIFY
#define WF_UNICONIFY 27
#endif
#ifndef SMALLER
#define SMALLER     0x4000
#endif
#ifndef OF_LASTOB
#define OF_LASTOB   LASTOB
#endif
#ifndef OS_DISABLED
#define OS_DISABLED DISABLED
#endif

#define MF_ARROW    0
#define MF_BUSY     2
#define MF_CROSS    5

#define FP_VA_START    0x4711
#define FP_AV_STARTED  0x4738
#define FP_SC_CHANGED  80
#define FP_SH_WDRAW    72     /* to the desktop: files on a drive changed */

/* ---- core types ---- */
typedef struct { unsigned char r, g, b; } RGB;

typedef struct {
    int w, h;
    unsigned char *pix;         /* w*h colour indices */
    RGB pal[256];
    int ncol;                   /* palette entries in use (2..256) */
    int transp;                 /* transparent index or -1 */
} Image;

/* how a document's colour indices become screen pixels */
typedef struct {
    short hw[256];              /* palette modes: hardware pixel value */
    unsigned long px[256];      /* true colour: device pixel value */
    unsigned char lum[256];     /* monochrome: luminance for dithering */
} ColourMap;

typedef struct Doc {
    struct Doc *next;
    short win, kind;
    Image img;
    unsigned char *undo_pix;
    RGB undo_pal[256];
    int undo_ncol, undo_ok;
    char path[256];
    char title[96];
    char info[96];
    int zoom, sx, sy;           /* magnification and scroll (image pixels) */
    int dirty, iconified, fulled;
    GRECT prev;
    ColourMap map;
    RGB dispal[256];            /* reduced palette if image has > pens */
    int dispal_ok;
    int dx0, dy0, dx1, dy1;     /* pending redraw rectangle (image coords) */
} Doc;

typedef struct {
    int w, h, hx, hy;
    unsigned char *pix, *mask;
    RGB pal[256];
    int ncol;
} Brush;

enum { PF_PLANAR, PF_PACKED, PF_TRUE };
enum { UI_WHITE, UI_BLACK, UI_LGREY, UI_DGREY };
enum { T_DOT, T_DRAW, T_LINE, T_RECT, T_FRECT, T_OVAL, T_FOVAL,
       T_FILL, T_AIR, T_TEXT, T_PICK, T_BRUSH, T_COUNT };
enum { M_MATTE, M_COLOR, M_REPLACE };

enum {
    CMD_NONE = 0, CMD_ABOUT,
    CMD_NEW, CMD_OPEN, CMD_SAVE, CMD_SAVEAS, CMD_CLOSE, CMD_PRINT, CMD_QUIT,
    CMD_UNDO, CMD_CUT, CMD_COPY, CMD_PASTE, CMD_CLEAR, CMD_SELALL,
    CMD_BR_BUILTIN, CMD_BR_FLIPH, CMD_BR_FLIPV, CMD_BR_ROT90,
    CMD_BR_DOUBLE, CMD_BR_HALVE, CMD_BR_PERSP, CMD_BR_LOAD, CMD_BR_SAVE,
    CMD_MODE_MATTE, CMD_MODE_COLOR, CMD_MODE_REPLACE,
    CMD_ZOOM_IN, CMD_ZOOM_OUT, CMD_ZOOM_1,
    CMD_SHOW_TOOLS, CMD_SHOW_PAL, CMD_SHOW_BRUSH, CMD_SHOW_TEXT, CMD_SHOW_PERSP
};

/* ---- non-modal panel windows ---- */
enum { WT_LABEL, WT_BUTTON, WT_RADIO, WT_CHECK, WT_SLIDER, WT_EDIT,
       WT_CUSTOM, WT_PROGRESS };
enum { PE_CLICK, PE_CHANGE, PE_RELEASE, PE_ENTER, PE_CLOSE };

#define PANEL_MAXW 40

typedef struct Widget {
    int type, id, group;
    short x, y, w, h;
    char label[48];
    int val, min, max;
    char *text;
    int textmax;
    int disabled;
    const unsigned short *icon;  /* 16x16 mono icon instead of a label */
} Widget;

struct Panel;
typedef void (*PanelEvent)(struct Panel *p, Widget *w, int ev,
                           short mx, short my, short mb);
typedef void (*PanelDraw)(struct Panel *p, Widget *w, short x, short y);

typedef struct Panel {
    struct Panel *next;
    short win, kind;
    char title[48];
    short w, h;                 /* work area size */
    short px, py;               /* work area position */
    int placed;
    Widget wd[PANEL_MAXW];
    int nwd;
    PanelEvent event;
    PanelDraw draw;
    int focus;                  /* index of focused edit widget or -1 */
    int iconified, transient;
    void *user;
} Panel;

typedef void (*FetchFn)(void *ctx, int y, int x0, int n, short *out);

/* ---- globals ---- */
extern short g_apid, g_vh, g_phys, g_vh_text, g_cw, g_ch, g_scrw, g_scrh;
extern GRECT g_desk, g_clip;
extern int g_busy, g_quit, g_quitting, g_iconify_ok, g_multitask;
extern int g_docpal;        /* 1 = load picture palettes into the hardware */
extern int g_tallpix;       /* pixels about twice as tall as wide (ST medium) */
extern Doc *g_docs, *g_active;
extern OBJECT *g_menu;

extern short g_planes, g_npens;
extern int g_pixfmt, g_eddi;
extern short g_pen2hw[256];
extern RGB g_syspal[256], g_loaded[256];
extern Doc *g_paldoc;
extern short g_ui[4];

extern int g_tool, g_prevtool, g_mode, g_fg, g_bg;
extern int g_bshape, g_bsize, g_use_custom, g_persp_ok;
extern Brush g_builtin, g_custom, g_persp_src;
extern Doc *g_pick_doc;
extern int g_pick_x, g_pick_y, g_pick_w, g_pick_h;

typedef struct { short id; char name[36]; } FontInfo;
#define MAXFONTS 64
extern int g_gdos, g_nfonts, g_font_sel, g_font_top, g_font_size, g_text_dirty;
extern FontInfo g_fonts[MAXFONTS];
extern char g_text[80];

/* ---- main.c ---- */
void handle_message(short *msg, int busy);
void mouse_sync(void);
void palette_sync(int force);
void app_command(int cmd);
void update_menu_checks(void);
int  is_our_window(short w);
void doc_close_request(Doc *d);
void try_quit(void);

/* ---- screen.c ---- */
void screen_init(void);
int  screen_has_clut(void);
int  nearest(const RGB *pal, int n, int r, int g, int b);
void screen_map_pal(const RGB *pal, int n, ColourMap *m, int direct);
void screen_map_doc(Doc *d);
void screen_remap_all(void);
void screen_set_palette(Doc *d, int force);
void screen_set_pen(int pen, RGB c);
void screen_update_ui(void);
unsigned long screen_truepixel(int r, int g, int b);
void screen_blit(int x, int y, int w, int h, const ColourMap *m,
                 FetchFn f, void *ctx);
void screen_blit_clip(const GRECT *clip, int x, int y, int w, int h,
                      const ColourMap *m, FetchFn f, void *ctx);
int  screen_mfdb_mask(MFDB *m, int w, int h, unsigned char *mask, int bgx);

/* ---- doc.c ---- */
int  image_alloc(Image *im, int w, int h);
void image_free(Image *im);
void image_default_palette(Image *im, int n);
Doc *doc_create(Image *im);
Doc *doc_new(int w, int h, int ncol);
int  doc_open_window(Doc *d);
void doc_destroy(Doc *d);
int  doc_valid(Doc *d);
Doc *doc_from_win(short w);
void doc_get_work(Doc *d, GRECT *r);
void doc_settitle(Doc *d);
void doc_set_dirty(Doc *d, int f);
void doc_info(Doc *d, int ix, int iy);
void doc_info_text(Doc *d, const char *s);
void doc_redraw(Doc *d, const GRECT *area);
void doc_redraw_full(Doc *d);
void docs_redraw_all(void);
void doc_sliders(Doc *d);
void doc_scroll(Doc *d, int sx, int sy);
void doc_arrow(Doc *d, int how);
void doc_hslide(Doc *d, int pos);
void doc_vslide(Doc *d, int pos);
void doc_sized(Doc *d, const GRECT *r);
void doc_fulled(Doc *d);
void doc_set_zoom(Doc *d, int z, int cx, int cy);
int  doc_screen_to_img(Doc *d, short mx, short my, int *ix, int *iy);
void doc_screen_to_img_raw(Doc *d, short mx, short my, int *ix, int *iy);
void doc_img_to_screen(Doc *d, int ix, int iy, short *x, short *y);
void doc_touch(Doc *d, int x0, int y0, int x1, int y1);
void doc_flush(Doc *d);
void doc_snapshot(Doc *d);
void doc_undo(Doc *d);
void doc_palette_changed(Doc *d);

/* ---- gui.c ---- */
OBJECT *menu_build(void);
int   menu_cmd(short obj);
short menu_obj(int cmd);
void  ui_box(short x, short y, short w, short h, int fill, int border);
void  ui_frame(short x, short y, short w, short h, int pen);
void  ui_text(short x, short y, const char *s, int pen);
void  ui_icon(short x, short y, const unsigned short *icon, int pen);
short ui_icon_h(void);
Widget *pw_add(Panel *p, int type, int id, short x, short y, short w,
               short h, const char *label);
Widget *pw_find(Panel *p, int id);
int   panel_open(Panel *p);
void  panel_close(Panel *p);
void  panel_close_event(Panel *p);
void  panel_moved(Panel *p, const GRECT *r);
void  panel_redraw(Panel *p, const GRECT *area);
void  panel_redraw_full(Panel *p);
void  panel_draw_widget(Panel *p, Widget *w);
void  panel_click(Panel *p, short mx, short my, short mb, short clicks);
int   panel_key(Panel *p, short key);
Panel *panel_from_win(short w);
void  panels_redraw_all(void);
void  panels_close_all(void);
void  progress_begin(const char *what);
int   progress(long done, long total);
void  progress_end(void);
void  progress_cancel(void);
void  gui_pump(void);
void  msg_show(const char *fmt, ...);
int   ask_show(const char *text, const char *b1, const char *b2,
               const char *b3, void (*cb)(int, void *), void *ud);

/* ---- panels.c ---- */
void panels_init(void);
void tools_show(void);
void palette_show(void);
void brushp_show(void);
void textp_show(void);
void persp_show(void);
void newpic_show(void);
void about_show(void);
void tools_panel_refresh(void);
void palette_panel_refresh(void);
void brush_panel_refresh(void);
void text_panel_refresh(void);
void persp_panel_refresh(void);

/* ---- tools.c ---- */
void set_tool(int t);
void tool_click(Doc *d, short mx, short my, short mb, short ks);

/* ---- brush.c ---- */
void brush_free(Brush *b);
int  brush_alloc(Brush *b, int w, int h);
int  brush_copy(Brush *dst, const Brush *src);
void brush_build_builtin(void);
int  brush_from_image(Brush *b, const Image *im, int x, int y, int w,
                      int h, int transp);
void brush_custom_changed(void);
void brush_flip_h(void);
void brush_flip_v(void);
void brush_rot90(void);
void brush_scale(int num, int den);
void brush_restore_builtin(void);
void brush_restore_original(void);
void picture_to_brush(Doc *d);
void persp_corners(int w, int h, int ax, int ay, int az, int depth,
                   double *q);
int  brush_perspective(int ax, int ay, int az, int depth);
int  brush_to_image(const Brush *b, Image *im, int transp);

/* ---- text.c ---- */
void gdos_init(void);
void fonts_ensure(void);
void gdos_exit(void);
Brush *text_brush(Doc *d);
void print_doc(Doc *d);

/* ---- clip.c ---- */
void clip_copy(void);
void clip_cut(void);
void clip_paste(void);
void clip_dir(char *dir);

/* ---- fileio.c ---- */
int  fsel_path(char *out, const char *title, const char *defname);
int  image_load(const char *path, Image *im, char *err);
int  image_save(const char *path, const Image *im, char *err);
void file_open(const char *path);
int  file_save(Doc *d);
int  file_save_as(Doc *d);
void brush_load(void);
void brush_save(void);
const char *path_base(const char *p);
const char *name_short(const char *path, char *buf, int max);
int  long_names_ok(const char *path);
void desk_refresh(const char *path);

/* ---- quant.c ---- */
int  mc_quantise(const RGB *cols, const unsigned long *wts, int n,
                 RGB *out, int maxout);
int  quant_rgb(const unsigned char *rgb, int w, int h, Image *im);

/* ---- icons.c ---- */
extern const unsigned short tool_icons[T_COUNT][16];

/* ---- fprexx.c: the STREX port FPAINT.1 ---- */
void fp_rexx_open(void);
void fp_rexx_close(void);
int  fp_rexx_message(short *msg, int busy);
int  fp_rexx_pending(void);
void fp_rexx_idle(void);
/* ---- formats ---- */
int iff_load(const char *path, Image *im, char *err);
int iff_save(const char *path, const Image *im, char *err);
int png_load(const char *path, Image *im, char *err);
int png_save(const char *path, const Image *im, char *err);
int img_load(const char *path, Image *im, char *err);
int img_save(const char *path, const Image *im, char *err);

#endif
