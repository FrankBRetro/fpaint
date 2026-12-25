/*
 * Copyright (c) 2026 Frank Bullen
 * SPDX-License-Identifier: MIT
 * See LICENSE for the full licence text.
 */
/*
 * FPaint - GEM clipboard (SCRAP.IMG in the scrap directory), so brushes
 * can be exchanged with other GEM programs.
 */
#include "fpaint.h"
#include <mint/osbind.h>
#include <mint/mintbind.h>
#include <ctype.h>
#include <unistd.h>

void clip_dir(char *dir)
{
    size_t n;

    dir[0] = 0;
    scrp_read(dir);
    if (!dir[0]) {
        long map = Drvmap();
        sprintf(dir, "%c:\\CLIPBRD", (map & 4) ? 'C' : 'A');
        Dcreate(dir);
        scrp_write(dir);
    }
    n = strlen(dir);
    if (n && dir[n - 1] != '\\' && dir[n - 1] != '/')
        strcat(dir, "\\");
}

static int is_scrap(const char *n)
{
    static const char want[] = "scrap.";
    int i;

    for (i = 0; want[i]; i++)
        if (tolower((unsigned char)n[i]) != want[i])
            return 0;
    return 1;
}

/*
 * Remove the old SCRAP.* files. Fsfirst()/Fsnext() only give 8.3 names,
 * so on MiNT the folder is read with Dopendir()/Dreaddir(); plain TOS
 * answers EINVFN (-32) and the Fsfirst() loop is used instead.
 */
static void clip_clean(const char *dir)
{
    char path[256], names[8][256], ent[260];
    size_t k = strlen(dir);
    long h;
    int n = 0, i;

    strcpy(path, dir);
    if (k > 3 && (path[k - 1] == '\\' || path[k - 1] == '/'))
        path[k - 1] = 0;
    h = Dopendir(path, 0);
    if (h < 0 && h >= -100)
    {
        _DTA dta, *old = Fgetdta();

        Fsetdta(&dta);
        sprintf(path, "%sSCRAP.*", dir);
        if (Fsfirst(path, 0) == 0)
        {
            do
            {
                sprintf(path, "%s%s", dir, dta.dta_name);
                unlink(path);
            } while (Fsnext() == 0);
        }
        Fsetdta(old);
        return;
    }
    while (n < 8 && Dreaddir(sizeof ent, h, ent) == 0)
        if (is_scrap(ent + 4) && strlen(dir) + strlen(ent + 4) < 256)
            sprintf(names[n++], "%s%s", dir, ent + 4);
    Dclosedir(h);
    for (i = 0; i < n; i++)
        unlink(names[i]);
}

static void announce(void)
{
    short msg[8];

    if (aes_global[0] < 0x400)
        return;
    msg[0] = FP_SC_CHANGED;
    msg[1] = g_apid;
    msg[2] = 0;
    msg[3] = 8;                         /* raster graphics */
    msg[4] = ('.' << 8) | 'I';
    msg[5] = ('M' << 8) | 'G';
    msg[6] = msg[7] = 0;
    shel_write(7, 0, 0, (char *)msg, NULL);
}

void clip_copy(void)
{
    char dir[256], err[128];
    Image im;
    int t;

    if (!g_use_custom || !g_custom.mask) {
        msg_show("Pick up a brush with the Brush|tool first, then Copy puts it|on the clipboard.");
        return;
    }
    t = g_bg < g_custom.ncol ? g_bg : 0;
    if (!brush_to_image(&g_custom, &im, t)) {
        msg_show("Not enough memory.");
        return;
    }
    clip_dir(dir);
    clip_clean(dir);
    strcat(dir, "SCRAP.IMG");
    progress_begin("Copying...");
    if (!img_save(dir, &im, err))
        msg_show("Could not write the clipboard:|%s", err);
    else
    {
        announce();
        desk_refresh(dir);
    }
    progress_end();
    image_free(&im);
}

void clip_cut(void)
{
    Doc *d = g_pick_doc;
    int y;

    clip_copy();
    if (!d || !doc_valid(d) || !g_use_custom)
        return;
    doc_snapshot(d);
    for (y = g_pick_y; y < g_pick_y + g_pick_h && y < d->img.h; y++)
        memset(d->img.pix + (long)y * d->img.w + g_pick_x,
               g_bg < d->img.ncol ? g_bg : 0, g_pick_w);
    doc_set_dirty(d, 1);
    doc_redraw_full(d);
}

void clip_paste(void)
{
    static const char *names[3] = { "SCRAP.IMG", "SCRAP.IFF", "SCRAP.PNG" };
    char dir[256], path[256], err[128];
    Image im;
    int i, ok = 0, t;

    clip_dir(dir);
    progress_begin("Pasting...");
    for (i = 0; i < 3 && !ok; i++) {
        sprintf(path, "%s%s", dir, names[i]);
        if (access(path, 0) == 0)
            ok = image_load(path, &im, err);
    }
    progress_end();
    if (!ok) {
        msg_show("The clipboard has no picture|FPaint can read.");
        return;
    }
    t = im.transp >= 0 ? im.transp : (g_bg < im.ncol ? g_bg : 0);
    if (brush_from_image(&g_custom, &im, 0, 0, im.w, im.h, t)) {
        g_use_custom = 1;
        g_pick_doc = NULL;
        brush_custom_changed();
        if (g_tool == T_BRUSH || g_tool == T_PICK || g_tool == T_FILL)
            set_tool(T_DOT);
    } else
        msg_show("Not enough memory|for that brush.");
    image_free(&im);
}
