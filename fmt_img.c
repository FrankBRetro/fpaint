/*
 * Copyright (c) 2026 Frank Bullen
 * SPDX-License-Identifier: MIT
 * See LICENSE for the full licence text.
 */
/*
 * FPaint - GEM bit image (.IMG) reader and writer, 1-8 planes,
 * with the XIMG palette extension.
 */
#include "fpaint.h"

static const RGB vdipal[16] = {
    { 255, 255, 255 }, {   0,   0,   0 }, { 255,   0,   0 }, {   0, 255,   0 },
    {   0,   0, 255 }, {   0, 255, 255 }, { 255, 255,   0 }, { 255,   0, 255 },
    { 192, 192, 192 }, { 128, 128, 128 }, { 128,   0,   0 }, {   0, 128,   0 },
    {   0,   0, 128 }, {   0, 128, 128 }, { 128, 128,   0 }, { 128,   0, 128 }
};

static unsigned int be16(const unsigned char *p)
{
    return (p[0] << 8) | p[1];
}

int img_load(const char *path, Image *im, char *err)
{
    FILE *f = fopen(path, "rb");
    unsigned char hb[16], *data = NULL, *pl = NULL;
    const unsigned char *s, *e;
    int hlen, planes, patlen, w, h, i, y, ok = 0;
    long flen, extra, bpl;

    if (!f) {
        strcpy(err, "Cannot open the file.");
        return 0;
    }
    fseek(f, 0, SEEK_END);
    flen = ftell(f);
    fseek(f, 0, SEEK_SET);
    if (fread(hb, 1, 16, f) != 16) {
        strcpy(err, "Not a GEM IMG file.");
        goto out;
    }
    hlen = be16(hb + 2);
    planes = be16(hb + 4);
    patlen = be16(hb + 6);
    w = be16(hb + 12);
    h = be16(hb + 14);
    if (hlen < 8 || patlen < 1 || patlen > 8 || w < 1 || h < 1) {
        strcpy(err, "Not a GEM IMG file.");
        goto out;
    }
    if (planes < 1 || planes > 8) {
        sprintf(err, "%d-plane IMG files are not supported.", planes);
        goto out;
    }
    if (w > MAXDIM || h > MAXDIM) {
        strcpy(err, "The picture is too large.");
        goto out;
    }
    data = malloc(flen + 16);
    if (!data) {
        strcpy(err, "Not enough memory.");
        goto out;
    }
    extra = (hlen - 8) * 2L;
    if (extra > flen - 16)
        extra = flen - 16;
    if (fread(data, 1, extra, f) != (size_t)extra) {
        strcpy(err, "The file is damaged.");
        goto out;
    }

    im->ncol = 1 << planes;
    if (planes == 1) {
        im->pal[0] = vdipal[0];
        im->pal[1] = vdipal[1];
    } else {
        for (i = 0; i < im->ncol; i++)
            im->pal[i] = vdipal[i & 15];
    }
    if (extra >= 6 && !memcmp(data, "XIMG", 4) && be16(data + 4) == 0) {
        for (i = 0; i < im->ncol && 6 + i * 6 + 6 <= extra; i++) {
            im->pal[i].r = (unsigned char)(((long)be16(data + 6 + i * 6) * 255 + 500) / 1000);
            im->pal[i].g = (unsigned char)(((long)be16(data + 8 + i * 6) * 255 + 500) / 1000);
            im->pal[i].b = (unsigned char)(((long)be16(data + 10 + i * 6) * 255 + 500) / 1000);
        }
    }

    {
        long n = (long)fread(data, 1, flen, f);
        s = data;
        e = data + n;
    }
    bpl = (w + 7) / 8;
    pl = malloc(bpl * planes);
    if (!pl || !image_alloc(im, w, h)) {
        strcpy(err, "Not enough memory.");
        goto out;
    }
    for (y = 0; y < h && s < e;) {
        int rep = 1, p, x, r;
        if (s + 3 < e && s[0] == 0 && s[1] == 0 && s[2] == 0xFF) {
            rep = s[3] ? s[3] : 1;
            s += 4;
        }
        for (p = 0; p < planes; p++) {
            unsigned char *d = pl + p * bpl;
            long n = 0;
            while (n < bpl && s < e) {
                int c = *s++, cnt, k, j;
                if (c == 0) {
                    if (s >= e) break;
                    cnt = *s++;
                    for (k = 0; k < cnt; k++)
                        for (j = 0; j < patlen; j++)
                            if (n < bpl && s + j < e)
                                d[n++] = s[j];
                    s += patlen;
                } else if (c == 0x80) {
                    if (s >= e) break;
                    cnt = *s++;
                    for (k = 0; k < cnt && s < e; k++, s++)
                        if (n < bpl)
                            d[n++] = *s;
                } else {
                    unsigned char v = (c & 0x80) ? 0xFF : 0;
                    cnt = c & 0x7F;
                    for (k = 0; k < cnt && n < bpl; k++)
                        d[n++] = v;
                }
            }
            while (n < bpl)
                d[n++] = 0;
        }
        for (x = 0; x < w; x++) {
            int v = 0, bit = 0x80 >> (x & 7);
            for (p = 0; p < planes; p++)
                if (pl[p * bpl + (x >> 3)] & bit)
                    v |= 1 << p;
            im->pix[(long)y * w + x] = (unsigned char)v;
        }
        for (r = 1; r < rep && y + r < h; r++)
            memcpy(im->pix + (long)(y + r) * w, im->pix + (long)y * w, w);
        y += rep;
        if (!progress(y, h)) {
            strcpy(err, "Cancelled.");
            goto out;
        }
    }
    ok = 1;
out:
    fclose(f);
    free(data);
    free(pl);
    return ok;
}

static void put16(FILE *f, unsigned int v)
{
    putc((v >> 8) & 255, f);
    putc(v & 255, f);
}

static long encode_plane(const unsigned char *d, long bpl, unsigned char *o)
{
    long i = 0, n = 0;

    while (i < bpl) {
        unsigned char b = d[i];
        if (b == 0 || b == 0xFF) {
            long run = 1;
            while (i + run < bpl && d[i + run] == b && run < 127)
                run++;
            o[n++] = (unsigned char)((b ? 0x80 : 0) | run);
            i += run;
        } else {
            long st = i;
            while (i < bpl && d[i] != 0 && d[i] != 0xFF && i - st < 255)
                i++;
            o[n++] = 0x80;
            o[n++] = (unsigned char)(i - st);
            memcpy(o + n, d + st, i - st);
            n += i - st;
        }
    }
    return n;
}

int img_save(const char *path, const Image *im, char *err)
{
    FILE *f;
    int planes = 1, ncols, i, y, p, x;
    long bpl = (im->w + 7) / 8;
    unsigned char *pl, *enc;

    while ((1 << planes) < im->ncol)
        planes++;
    if (planes == 3)
        planes = 4;
    if (planes > 4 && planes < 8)
        planes = 8;
    ncols = 1 << planes;
    pl = malloc(bpl);
    enc = malloc(bpl * 2 + 16);
    f = fopen(path, "wb");
    if (!pl || !enc || !f) {
        strcpy(err, f ? "Not enough memory." : "Cannot create the file.");
        free(pl);
        free(enc);
        if (f)
            fclose(f);
        return 0;
    }
    put16(f, 1);
    put16(f, 11 + 3 * ncols);
    put16(f, planes);
    put16(f, 2);
    put16(f, 372);
    put16(f, 372);
    put16(f, im->w);
    put16(f, im->h);
    fwrite("XIMG", 1, 4, f);
    put16(f, 0);
    for (i = 0; i < ncols; i++) {
        RGB c = i < im->ncol ? im->pal[i] : im->pal[0];
        put16(f, (unsigned int)(((long)c.r * 1000 + 127) / 255));
        put16(f, (unsigned int)(((long)c.g * 1000 + 127) / 255));
        put16(f, (unsigned int)(((long)c.b * 1000 + 127) / 255));
    }
    for (y = 0; y < im->h;) {
        const unsigned char *row = im->pix + (long)y * im->w;
        int rep = 1;
        while (y + rep < im->h && rep < 255 &&
               !memcmp(row, row + (long)rep * im->w, im->w))
            rep++;
        if (rep > 1) {
            putc(0, f);
            putc(0, f);
            putc(0xFF, f);
            putc(rep, f);
        }
        for (p = 0; p < planes; p++) {
            memset(pl, 0, bpl);
            for (x = 0; x < im->w; x++)
                if (row[x] & (1 << p))
                    pl[x >> 3] |= 0x80 >> (x & 7);
            fwrite(enc, 1, encode_plane(pl, bpl, enc), f);
        }
        y += rep;
        if (!progress(y, im->h))
            break;
    }
    i = ferror(f);
    fclose(f);
    free(pl);
    free(enc);
    if (i || y < im->h) {
        strcpy(err, i ? "Write error (disk full?)." : "Cancelled.");
        return 0;
    }
    return 1;
}
