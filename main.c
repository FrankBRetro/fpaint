/*
 * Copyright (c) 2026 Frank Bullen
 * SPDX-License-Identifier: MIT
 * See LICENSE for the full licence text.
 */
/*
 * FPaint - main program: AES/VDI setup, event loop, commands,
 * palette switching and mouse form management.
 */
#include "fpaint.h"
#include <mint/osbind.h>

short g_apid, g_vh, g_phys, g_vh_text, g_cw, g_ch, g_scrw, g_scrh;
GRECT g_desk;
int g_busy, g_quit, g_quitting, g_iconify_ok, g_multitask;
int g_docpal, g_tallpix;
Doc *g_docs, *g_active;
OBJECT *g_menu;

static short cur_mform = -1;
static int term_pending;
static char reg_name[] = "  FPaint ";

int is_our_window(short w)
{
    return w > 0 && (doc_from_win(w) != NULL || panel_from_win(w) != NULL);
}

/*
 * The crosshair or busy bee is only shown while the pointer is over the
 * work area of one of our paint windows. Everywhere else we leave the
 * arrow so we never fight other applications for the mouse form.
 */
void mouse_sync(void)
{
    short mx, my, mb, ks, w, want = -1;
    GRECT r;
    Doc *d;

    graf_mkstate(&mx, &my, &mb, &ks);
    w = wind_find(mx, my);
    d = doc_from_win(w);
    if (d && !d->iconified) {
        wind_get_grect(w, WF_WORKXYWH, &r);
        if (mx >= r.g_x && my >= r.g_y &&
            mx < r.g_x + r.g_w && my < r.g_y + r.g_h)
            want = g_busy ? MF_BUSY : MF_CROSS;
    }
    if (want == cur_mform)
        return;
    graf_mouse(want < 0 ? MF_ARROW : want, NULL);
    cur_mform = want;
}

/*
 * The system palette is used unless the user switches on "Picture
 * palette" in the Palette window. Then the active picture's palette is
 * loaded while one of our windows is on top, and the system palette is
 * put back as soon as another application (or the desktop) is in front.
 */
void palette_sync(int force)
{
    short top = 0, owner = -1, d1, d2;
    int ours;
    Doc *want = NULL, *old_active = g_active, *td;

    wind_get(0, WF_TOP, &top, &owner, &d1, &d2);
    if (aes_global[0] >= 0x400 && g_multitask)
        ours = (owner == g_apid) || is_our_window(top);
    else
        ours = (top <= 0) || is_our_window(top);

    if (g_active && !doc_valid(g_active))
        g_active = g_docs;
    if (ours) {
        td = doc_from_win(top);
        if (td)
            g_active = td;
        if (g_docpal && g_active && !g_active->iconified)
            want = g_active;
    }
    if (want != g_paldoc || force) {
        int clut = screen_has_clut();
        screen_set_palette(want, force);
        if (clut) {
            screen_remap_all();
            docs_redraw_all();
            panels_redraw_all();
            return;
        }
    }
    if (g_active != old_active)
        palette_panel_refresh();
}

static void update_coords(void)
{
    static int lx = -2, ly = -2;
    static Doc *ld;
    short mx, my, mb, ks;
    int ix, iy;
    Doc *d;

    graf_mkstate(&mx, &my, &mb, &ks);
    d = doc_from_win(wind_find(mx, my));
    if (!d || d->iconified)
        return;
    if (!doc_screen_to_img(d, mx, my, &ix, &iy))
        ix = iy = -1;
    if (d == ld && ix == lx && iy == ly)
        return;
    ld = d; lx = ix; ly = iy;
    doc_info(d, ix, iy);
}

/* ---------------- closing and quitting ---------------- */

static void close_cb(int choice, void *ud)
{
    Doc *d = ud;

    if (!doc_valid(d))
        return;
    if (choice == 1) {
        if (!file_save(d) || d->dirty) {
            g_quitting = 0;
            return;
        }
        doc_destroy(d);
    } else if (choice == 2) {
        doc_destroy(d);
    } else {
        g_quitting = 0;
        return;
    }
    if (g_quitting)
        try_quit();
}

void doc_close_request(Doc *d)
{
    char buf[160], sn[32];

    if (d->dirty) {
        sprintf(buf, "Save changes to|%s?",
                d->path[0] ? name_short(d->path, sn, 30) : "Untitled");
        ask_show(buf, "Save", "Discard", "Cancel", close_cb, d);
        return;
    }
    doc_destroy(d);
    if (g_quitting)
        try_quit();
}

void try_quit(void)
{
    Doc *d;

    g_quitting = 1;
    for (d = g_docs; d; d = d->next)
        if (d->dirty) {
            if (d->win > 0)
                wind_set(d->win, WF_TOP, 0, 0, 0, 0);
            doc_close_request(d);
            return;
        }
    g_quit = 1;
}

/* ---------------- VA_START / command line ---------------- */

static void open_cmdline(const char *s)
{
    char buf[256];
    int n;

    while (*s) {
        while (*s == ' ')
            s++;
        if (!*s)
            break;
        n = 0;
        if (*s == '\'' || *s == '"') {
            /* AV protocol: a name with spaces is quoted, and a quote
               inside it is doubled */
            char q = *s++;
            while (*s && n < 255)
            {
                if (*s == q)
                {
                    if (s[1] != q)
                        break;
                    s++;
                }
                buf[n++] = *s++;
            }
            if (*s)
                s++;
        } else {
            while (*s && *s != ' ' && n < 255)
                buf[n++] = *s++;
        }
        buf[n] = 0;
        if (n)
            file_open(buf);
    }
}

static void va_start_msg(short *msg)
{
    short reply[8];
    char *cmd = (char *)(((unsigned long)(unsigned short)msg[3] << 16) |
                         (unsigned short)msg[4]);

    if (cmd)
        open_cmdline(cmd);
    reply[0] = FP_AV_STARTED;
    reply[1] = g_apid;
    reply[2] = 0;
    reply[3] = msg[3];
    reply[4] = msg[4];
    reply[5] = reply[6] = reply[7] = 0;
    appl_write(msg[1], 16, reply);
}

/* ---------------- messages ---------------- */

void handle_message(short *msg, int busy)
{
    Doc *d;
    Panel *p;
    GRECT r;

    /* STREX first: msg[3] isn't a window; while busy, kept for later */
    if (fp_rexx_message(msg, busy))
        return;
    d = doc_from_win(msg[3]);
    p = d ? NULL : panel_from_win(msg[3]);

    r.g_x = msg[4]; r.g_y = msg[5]; r.g_w = msg[6]; r.g_h = msg[7];

    switch (msg[0]) {
    case MN_SELECTED:
        menu_tnormal(g_menu, msg[3], 1);
        if (!busy)
            app_command(menu_cmd(msg[4]));
        break;
    case WM_REDRAW:
        if (d)
            doc_redraw(d, &r);
        else if (p)
            panel_redraw(p, &r);
        break;
    case WM_TOPPED:
        if (d || p)
            wind_set(msg[3], WF_TOP, 0, 0, 0, 0);
        palette_sync(0);
        break;
    case WM_NEWTOP:
    case WM_ONTOP:
    case WM_UNTOPPED:
        palette_sync(0);
        break;
    case WM_BOTTOMED:
        if (d || p)
            wind_set(msg[3], WF_BOTTOM, 0, 0, 0, 0);
        palette_sync(0);
        break;
    case WM_CLOSED:
        if (busy && !p)
            break;
        if (d)
            doc_close_request(d);
        else if (p)
            panel_close_event(p);
        break;
    case WM_MOVED:
        if (d)
            wind_set_grect(msg[3], WF_CURRXYWH, &r);
        else if (p)
            panel_moved(p, &r);
        break;
    case WM_SIZED:
        if (d)
            doc_sized(d, &r);
        break;
    case WM_FULLED:
        if (d)
            doc_fulled(d);
        break;
    case WM_ARROWED:
        if (d)
            doc_arrow(d, msg[4]);
        break;
    case WM_HSLID:
        if (d)
            doc_hslide(d, msg[4]);
        break;
    case WM_VSLID:
        if (d)
            doc_vslide(d, msg[4]);
        break;
    case WM_ICONIFY:
    case WM_ALLICONIFY:
        if (!d && !p)
            break;
        wind_set_grect(msg[3], WF_ICONIFY, &r);
        if (d)
            d->iconified = 1;
        else
            p->iconified = 1;
        palette_sync(0);
        break;
    case WM_UNICONIFY:
        if (!d && !p)
            break;
        wind_set_grect(msg[3], WF_UNICONIFY, &r);
        if (d)
            d->iconified = 0;
        else
            p->iconified = 0;
        palette_sync(0);
        break;
    case AP_TERM:
        if (busy) {
            progress_cancel();
            term_pending = 1;
        } else
            try_quit();
        break;
    case FP_VA_START:
        if (!busy)
            va_start_msg(msg);
        break;
    }
}

/* ---------------- commands ---------------- */

static void zoom_cmd(Doc *d, int dir)
{
    short mx, my, mb, ks;
    int cx, cy, z;
    GRECT wk;

    doc_get_work(d, &wk);
    graf_mkstate(&mx, &my, &mb, &ks);
    if (!doc_screen_to_img(d, mx, my, &cx, &cy)) {
        cx = d->sx + wk.g_w / d->zoom / 2;
        cy = d->sy + wk.g_h / d->zoom / 2;
    }
    z = dir > 0 ? d->zoom * 2 : dir < 0 ? d->zoom / 2 : 1;
    doc_set_zoom(d, z, cx, cy);
}

void update_menu_checks(void)
{
    if (!g_menu)
        return;
    menu_icheck(g_menu, menu_obj(CMD_MODE_MATTE), g_mode == M_MATTE);
    menu_icheck(g_menu, menu_obj(CMD_MODE_COLOR), g_mode == M_COLOR);
    menu_icheck(g_menu, menu_obj(CMD_MODE_REPLACE), g_mode == M_REPLACE);
}

static void set_mode(int m)
{
    g_mode = m;
    update_menu_checks();
    tools_panel_refresh();
}

void app_command(int cmd)
{
    Doc *d = g_active;

    if (d && !doc_valid(d))
        d = g_active = g_docs;

    switch (cmd) {
    case CMD_ABOUT:     about_show(); break;
    case CMD_NEW:       newpic_show(); break;
    case CMD_OPEN:      file_open(NULL); break;
    case CMD_SAVE:      if (d) file_save(d); break;
    case CMD_SAVEAS:    if (d) file_save_as(d); break;
    case CMD_CLOSE:     if (d) doc_close_request(d); break;
    case CMD_PRINT:     if (d) print_doc(d); break;
    case CMD_QUIT:      try_quit(); break;
    case CMD_UNDO:      if (d) doc_undo(d); break;
    case CMD_CUT:       clip_cut(); break;
    case CMD_COPY:      clip_copy(); break;
    case CMD_PASTE:     clip_paste(); break;
    case CMD_CLEAR:
        if (d) {
            doc_snapshot(d);
            memset(d->img.pix, g_bg < d->img.ncol ? g_bg : 0,
                   (long)d->img.w * d->img.h);
            doc_set_dirty(d, 1);
            doc_redraw_full(d);
        }
        break;
    case CMD_SELALL:    if (d) picture_to_brush(d); break;
    case CMD_BR_BUILTIN: brush_restore_builtin(); break;
    case CMD_BR_FLIPH:  brush_flip_h(); break;
    case CMD_BR_FLIPV:  brush_flip_v(); break;
    case CMD_BR_ROT90:  brush_rot90(); break;
    case CMD_BR_DOUBLE: brush_scale(2, 1); break;
    case CMD_BR_HALVE:  brush_scale(1, 2); break;
    case CMD_BR_PERSP:  persp_show(); break;
    case CMD_BR_LOAD:   brush_load(); break;
    case CMD_BR_SAVE:   brush_save(); break;
    case CMD_MODE_MATTE:   set_mode(M_MATTE); break;
    case CMD_MODE_COLOR:   set_mode(M_COLOR); break;
    case CMD_MODE_REPLACE: set_mode(M_REPLACE); break;
    case CMD_ZOOM_IN:   if (d) zoom_cmd(d, 1); break;
    case CMD_ZOOM_OUT:  if (d) zoom_cmd(d, -1); break;
    case CMD_ZOOM_1:    if (d) zoom_cmd(d, 0); break;
    case CMD_SHOW_TOOLS: tools_show(); break;
    case CMD_SHOW_PAL:  palette_show(); break;
    case CMD_SHOW_BRUSH: brushp_show(); break;
    case CMD_SHOW_TEXT: textp_show(); break;
    case CMD_SHOW_PERSP: persp_show(); break;
    }
}

/* ---------------- input ---------------- */

static void handle_button(short mx, short my, short mb, short ks, short clicks)
{
    short w = wind_find(mx, my), top, dd;
    Panel *p;
    Doc *d;
    GRECT r;

    if (!mb)
        mb = 1;
    if ((p = panel_from_win(w)) != NULL) {
        panel_click(p, mx, my, mb, clicks);
        return;
    }
    if ((d = doc_from_win(w)) == NULL || d->iconified)
        return;
    wind_get(0, WF_TOP, &top, &dd, &dd, &dd);
    if (top != w) {
        wind_set(w, WF_TOP, 0, 0, 0, 0);
        palette_sync(0);
        return;
    }
    doc_get_work(d, &r);
    if (mx >= r.g_x && my >= r.g_y &&
        mx < r.g_x + r.g_w && my < r.g_y + r.g_h)
        tool_click(d, mx, my, mb, ks);
}

static void change_fg(int delta)
{
    Doc *d = g_active;
    int n = d ? d->img.ncol : 256;

    g_fg = (g_fg + delta + n) % n;
    palette_panel_refresh();
}

static void handle_key(short key, short ks)
{
    short top, dd;
    Panel *p;
    Doc *d = g_active;
    int a = key & 0xff, s = (key >> 8) & 0xff;

    wind_get(0, WF_TOP, &top, &dd, &dd, &dd);
    p = panel_from_win(top);
    if (p && panel_key(p, key))
        return;
    if (d && !doc_valid(d))
        d = NULL;

    if (ks & K_CTRL) {
        switch (a) {
        case 14: app_command(CMD_NEW); break;
        case 15: app_command(CMD_OPEN); break;
        case 19: app_command(CMD_SAVE); break;
        case 23: app_command(CMD_CLOSE); break;
        case 16: app_command(CMD_PRINT); break;
        case 17: app_command(CMD_QUIT); break;
        case 26: app_command(CMD_UNDO); break;
        case 24: app_command(CMD_CUT); break;
        case 3:  app_command(CMD_COPY); break;
        case 22: app_command(CMD_PASTE); break;
        }
        return;
    }
    switch (s) {
    case 0x61: app_command(CMD_UNDO); return;
    case 0x62: app_command(CMD_ABOUT); return;
    case 0x3b: app_command(CMD_MODE_MATTE); return;
    case 0x3c: app_command(CMD_MODE_COLOR); return;
    case 0x3d: app_command(CMD_MODE_REPLACE); return;
    case 0x48: if (d) doc_arrow(d, 2); return;   /* cursor keys scroll */
    case 0x50: if (d) doc_arrow(d, 3); return;
    case 0x4b: if (d) doc_arrow(d, 6); return;
    case 0x4d: if (d) doc_arrow(d, 7); return;
    }
    switch (a) {
    case 's': set_tool(T_DOT); break;
    case 'd': set_tool(T_DRAW); break;
    case 'v': set_tool(T_LINE); break;
    case 'r': set_tool(T_RECT); break;
    case 'R': set_tool(T_FRECT); break;
    case 'e': set_tool(T_OVAL); break;
    case 'E': set_tool(T_FOVAL); break;
    case 'f': set_tool(T_FILL); break;
    case 'a': set_tool(T_AIR); break;
    case 't': set_tool(T_TEXT); textp_show(); break;
    case ',': set_tool(T_PICK); break;
    case 'b': set_tool(T_BRUSH); break;
    case '.': app_command(CMD_BR_BUILTIN); break;
    case 'x': app_command(CMD_BR_FLIPH); break;
    case 'y': app_command(CMD_BR_FLIPV); break;
    case 'z': app_command(CMD_BR_ROT90); break;
    case 'h': app_command(CMD_BR_HALVE); break;
    case 'H': app_command(CMD_BR_DOUBLE); break;
    case 'p': app_command(CMD_BR_PERSP); break;
    case 'u': app_command(CMD_UNDO); break;
    case '>': app_command(CMD_ZOOM_IN); break;
    case '<': app_command(CMD_ZOOM_OUT); break;
    case '=': app_command(CMD_ZOOM_1); break;
    case '[': change_fg(-1); break;
    case ']': change_fg(1); break;
    case '+':
        if (g_bsize < 32) g_bsize++;
        g_use_custom = 0;
        brush_build_builtin();
        brush_panel_refresh();
        break;
    case '-':
        if (g_bsize > 1) g_bsize--;
        g_use_custom = 0;
        brush_build_builtin();
        brush_panel_refresh();
        break;
    }
}

static void new_default_doc(void)
{
    int w = 320, h = 200, n = 16;

    if (g_planes == 1) { w = 640; h = 400; n = 2; }
    else if (g_planes == 2) { w = 640; h = 200; n = 4; }
    else if (g_planes >= 8) {
        w = g_desk.g_w - 96; h = g_desk.g_h - 96;
        if (w > 640) w = 640;
        if (h > 480) h = 480;
        if (w < 320) w = 320;
        if (h < 200) h = 200;
        n = 256;
    }
    doc_new(w, h, n);
}

static void event_loop(void)
{
    short msg[8], mx, my, mb, ks, key, clicks, ev;

    while (!g_quit) {
        /* 0x101: report the first click of either button at once.
           (0x102 made the AES wait out the double-click time first.) */
        ev = evnt_multi(MU_MESAG | MU_BUTTON | MU_KEYBD | MU_TIMER,
                        0x101, 3, 0,
                        0, 0, 0, 0, 0, 0, 0, 0, 0, 0,
                        msg, fp_rexx_pending() ? 0L : 150L, &mx, &my, &mb, &ks, &key, &clicks);
        if (ev & MU_MESAG)
            handle_message(msg, 0);
        if (!g_busy)
            fp_rexx_idle();
        if (ev & MU_BUTTON)
            handle_button(mx, my, mb, ks, clicks);
        if (ev & MU_KEYBD)
            handle_key(key, ks);
        if (ev & MU_TIMER)
            palette_sync(0);
        if (term_pending && !g_busy) {
            term_pending = 0;
            try_quit();
        }
        mouse_sync();
        update_coords();
    }
}

int main(int argc, char *argv[])
{
    short work_in[11], work_out[57], d, i, o1, o2, o3, o4;

    g_apid = appl_init();
    if (g_apid < 0)
        return 1;
    g_phys = graf_handle(&g_cw, &g_ch, &d, &d);
    for (i = 0; i < 10; i++)
        work_in[i] = 1;
    work_in[10] = 2;
    g_vh = g_phys;
    v_opnvwk(work_in, &g_vh, work_out);
    if (g_vh <= 0) {
        form_alert(1, "[3][FPaint could not open|a VDI workstation.][ Quit ]");
        appl_exit();
        return 1;
    }
    g_scrw = work_out[0] + 1;
    g_scrh = work_out[1] + 1;
    g_tallpix = work_out[4] > work_out[3] * 3 / 2;
    g_vh_text = g_phys;
    v_opnvwk(work_in, &g_vh_text, work_out);
    if (g_vh_text <= 0)
        g_vh_text = g_vh;

    wind_get_grect(0, WF_WORKXYWH, &g_desk);
    g_multitask = (aes_global[1] != 1);
    if (aes_global[0] >= 0x400) {
        /* 0x0001: we handle AP_TERM (save or ask, then quit);
           0x0100: the file selector may return long names */
        shel_write(9, 0x0101, 0, NULL, NULL);
        if (appl_getinfo(11, &o1, &o2, &o3, &o4) && (o1 & 0x80))
            g_iconify_ok = 1;
    }
    if (g_multitask)
        menu_register(g_apid, reg_name);
    graf_mouse(MF_ARROW, NULL);

    screen_init();
    gdos_init();
    brush_build_builtin();

    g_menu = menu_build();
    if (!g_menu) {
        form_alert(1, "[3][Out of memory.][ Quit ]");
        v_clsvwk(g_vh);
        appl_exit();
        return 1;
    }
    menu_bar(g_menu, 1);
    update_menu_checks();
    panels_init();
    tools_show();
    palette_show();

    for (i = 1; i < argc; i++)
        file_open(argv[i]);
    if (!g_docs)
        new_default_doc();
    palette_sync(0);
    fp_rexx_open();                         /* FPAINT.1, where STREX can work */

    event_loop();

    fp_rexx_close();
    screen_set_palette(NULL, 0);
    while (g_docs)
        doc_destroy(g_docs);
    panels_close_all();
    menu_bar(g_menu, 0);
    gdos_exit();
    if (g_vh_text != g_vh)
        v_clsvwk(g_vh_text);
    v_clsvwk(g_vh);
    appl_exit();
    return 0;
}
