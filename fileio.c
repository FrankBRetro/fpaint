/*
 * Copyright (c) 2026 Frank Bullen
 * SPDX-License-Identifier: MIT
 * See LICENSE for the full licence text.
 */
/*
 * FPaint - file selector, format detection, open/save of pictures
 * and brushes.
 */
#include "fpaint.h"
#include <mint/osbind.h>
#include <mint/mintbind.h>
#include <ctype.h>

/* Both file selector buffers are 256 bytes: the AES may return long names
   (we ask for them with shel_write(9, 0x0101) in main.c). */
static char fs_dir[256], fs_name[256];

static void fs_init(void)
{
    int drv;
    size_t n;

    if (fs_dir[0])
        return;
    drv = Dgetdrv();
    fs_dir[0] = 'A' + drv;
    fs_dir[1] = ':';
    fs_dir[2] = 0;
    Dgetpath(fs_dir + 2, 0);
    n = strlen(fs_dir);
    if (fs_dir[n - 1] != '\\')
        strcat(fs_dir, "\\");
    strcat(fs_dir, "*.*");
}

int fsel_path(char *out, const char *title, const char *defname)
{
    short btn = 0;
    char *p;

    fs_init();
    if (defname) {
        strncpy(fs_name, defname, sizeof fs_name - 1);
        fs_name[sizeof fs_name - 1] = 0;
    }
    if (!fsel_exinput(fs_dir, fs_name, &btn, (char *)title) || !btn || !fs_name[0])
        return 0;
    strcpy(out, fs_dir);
    p = strrchr(out, '\\');
    if (p)
        p[1] = 0;
    else
        out[0] = 0;
    if (strlen(out) + strlen(fs_name) > 255)
    {
        msg_show("That path and name are too long.");
        return 0;
    }
    strcat(out, fs_name);
    return 1;
}

/*
 * The file name of a path, shortened in the middle with "..." to at most
 * max characters, for window titles and messages (an alert line holds
 * about 30 characters). buf must hold max + 1 bytes.
 */
const char *name_short(const char *path, char *buf, int max)
{
    const char *n = path_base(path);
    int len = (int)strlen(n), head, tail;

    if (len <= max)
        return n;
    head = (max - 3) / 2;
    tail = max - 3 - head;
    memcpy(buf, n, head);
    memcpy(buf + head, "...", 3);
    strcpy(buf + head + 3, n + len - tail);
    return buf;
}

/*
 * Does the drive and folder of path take names longer than 8.3?
 * Dpathconf(3) is the longest name; plain TOS has no such call and
 * returns an error, which also means 8.3.
 */
int long_names_ok(const char *path)
{
    char dir[256];
    const char *b = path_base(path);
    long n;

    if (b == path)
        strcpy(dir, ".");
    else
    {
        size_t k = (size_t)(b - path);
        memcpy(dir, path, k);
        dir[k] = 0;
    }
    n = Dpathconf(dir, 3);
    return n > 12;
}

/*
 * Tell the desktop that files on path's drive changed (SH_WDRAW), so a
 * window showing that folder is redrawn with the new file in it.
 * The desktop is application 0. When FPaint itself is application 0
 * (single-tasking TOS) there is no desktop running to tell.
 */
void desk_refresh(const char *path)
{
    short msg[8];

    if (g_apid == 0)
        return;
    msg[0] = FP_SH_WDRAW;
    msg[1] = g_apid;
    msg[2] = 0;
    if (path[0] && path[1] == ':')
        msg[3] = (short)(toupper((unsigned char)path[0]) - 'A');
    else
        msg[3] = (short)Dgetdrv();
    msg[4] = msg[5] = msg[6] = msg[7] = 0;
    appl_write(0, 16, msg);
}

/*
 * A name typed without an extension gets one. On a TOS (8.3) drive the
 * name is cut to 8 characters first, so no LONGNA~1 style names appear.
 */
static void add_ext(char *path)
{
    char *b = (char *)path_base(path);

    if (strrchr(b, '.'))
        return;
    if (long_names_ok(path))
    {
        if (strlen(path) + 4 <= 255)
            strcat(path, ".iff");
        return;
    }
    if (strlen(b) > 8)
        b[8] = 0;
    strcat(path, ".IFF");
}

static int ext_is(const char *path, const char *ext)
{
    const char *e = strrchr(path_base(path), '.');
    int i;

    if (!e)
        return 0;
    for (i = 0; ext[i]; i++)
        if (toupper((unsigned char)e[i]) != ext[i])
            return 0;
    return e[i] == 0;
}

int image_load(const char *path, Image *im, char *err)
{
    unsigned char hdr[16];
    FILE *f;
    size_t n;
    int ok;

    memset(im, 0, sizeof *im);
    im->transp = -1;
    f = fopen(path, "rb");
    if (!f) {
        strcpy(err, "Cannot open the file.");
        return 0;
    }
    n = fread(hdr, 1, sizeof hdr, f);
    fclose(f);
    if (n >= 12 && !memcmp(hdr, "FORM", 4))
        ok = iff_load(path, im, err);
    else if (n >= 8 && hdr[0] == 0x89 && !memcmp(hdr + 1, "PNG", 3))
        ok = png_load(path, im, err);
    else if (n >= 16 && hdr[0] == 0 && hdr[2] == 0)
        ok = img_load(path, im, err);
    else {
        strcpy(err, "Not an IFF, PNG or IMG file.");
        return 0;
    }
    if (ok && im->ncol < 2)
        im->ncol = 2;
    if (!ok)
        image_free(im);
    return ok;
}

int image_save(const char *path, const Image *im, char *err)
{
    if (ext_is(path, ".PNG"))
        return png_save(path, im, err);
    if (ext_is(path, ".IMG"))
        return img_save(path, im, err);
    return iff_save(path, im, err);
}

void file_open(const char *path)
{
    char buf[256], err[128], sn[32];
    Image im;
    Doc *d;

    if (!path) {
        if (!fsel_path(buf, "Open picture (IFF, PNG, IMG)", ""))
            return;
        path = buf;
    }
    progress_begin("Loading...");
    if (!image_load(path, &im, err)) {
        progress_end();
        msg_show("Could not load %s|%s", name_short(path, sn, 30), err);
        return;
    }
    progress_end();
    d = doc_create(&im);
    if (!d) {
        image_free(&im);
        msg_show("Not enough memory.");
        return;
    }
    strncpy(d->path, path, sizeof d->path - 1);
    if (!doc_open_window(d)) {
        doc_destroy(d);
        return;
    }
    g_active = d;
    if (g_fg >= d->img.ncol) g_fg = 1;
    if (g_bg >= d->img.ncol) g_bg = 0;
    palette_sync(0);
}

static int save_to(Doc *d, const char *path)
{
    char err[128], sn[32];
    int ok;

    progress_begin("Saving...");
    ok = image_save(path, &d->img, err);
    progress_end();
    if (!ok) {
        msg_show("Could not save %s|%s", name_short(path, sn, 30), err);
        return 0;
    }
    if (path != d->path)
        strncpy(d->path, path, sizeof d->path - 1);
    d->dirty = 0;
    doc_settitle(d);
    desk_refresh(path);
    return 1;
}

int file_save(Doc *d)
{
    if (!d->path[0])
        return file_save_as(d);
    return save_to(d, d->path);
}

int file_save_as(Doc *d)
{
    char buf[256];
    const char *base = d->path[0] ? path_base(d->path) : "UNTITLED.IFF";

    if (!fsel_path(buf, "Save as (.IFF, .PNG or .IMG)", base))
        return 0;
    add_ext(buf);
    return save_to(d, buf);
}

void brush_load(void)
{
    char buf[256], err[128], sn[32];
    Image im;
    int t;

    if (!fsel_path(buf, "Load brush", ""))
        return;
    progress_begin("Loading brush...");
    if (!image_load(buf, &im, err)) {
        progress_end();
        msg_show("Could not load %s|%s", name_short(buf, sn, 30), err);
        return;
    }
    progress_end();
    t = im.transp >= 0 ? im.transp : 0;
    if (brush_from_image(&g_custom, &im, 0, 0, im.w, im.h, t)) {
        g_use_custom = 1;
        g_pick_doc = NULL;
        brush_custom_changed();
    } else
        msg_show("Not enough memory|for that brush.");
    image_free(&im);
}

void brush_save(void)
{
    char buf[256], err[128], sn[32];
    Image im;
    int ok;

    if (!g_use_custom || !g_custom.mask) {
        msg_show("There is no custom brush.|Pick one up with the Brush tool.");
        return;
    }
    if (!fsel_path(buf, "Save brush (.IFF, .PNG or .IMG)", "BRUSH.IFF"))
        return;
    add_ext(buf);
    if (!brush_to_image(&g_custom, &im, g_bg < g_custom.ncol ? g_bg : 0)) {
        msg_show("Not enough memory.");
        return;
    }
    progress_begin("Saving brush...");
    ok = image_save(buf, &im, err);
    progress_end();
    if (!ok)
        msg_show("Could not save %s|%s", name_short(buf, sn, 30), err);
    else
        desk_refresh(buf);
    image_free(&im);
}
