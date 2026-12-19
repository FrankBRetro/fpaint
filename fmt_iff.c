/*
 * Copyright (c) 2026 Frank Bullen
 * SPDX-License-Identifier: MIT
 * See LICENSE for the full licence text.
 */
/*
 * FPaint - IFF ILBM / PBM reader and ILBM writer.
 * Reads 1-8 bitplanes, EHB, HAM6/HAM8, 24-bit deep ILBM, masking and
 * ByteRun1 compression, and Deluxe Paint PBM (chunky) files.
 */
#include "fpaint.h"

static unsigned long be32(const unsigned char *p)
{
    return ((unsigned long)p[0] << 24) | ((unsigned long)p[1] << 16) |
           ((unsigned long)p[2] << 8) | p[3];
}

static unsigned int be16(const unsigned char *p)
{
    return (p[0] << 8) | p[1];
}

static unsigned char *read_all(const char *path, long *len)
{
    FILE *f = fopen(path, "rb");
    unsigned char *b;

    if (!f)
        return NULL;
    fseek(f, 0, SEEK_END);
    *len = ftell(f);
    fseek(f, 0, SEEK_SET);
    b = malloc(*len + 16);
    if (b && fread(b, 1, *len, f) != (size_t)*len) {
        free(b);
        b = NULL;
    }
    fclose(f);
    return b;
}

static const unsigned char *unpack(const unsigned char *s, const unsigned char *e,
                                   unsigned char *d, long n)
{
    long o = 0;

    while (o < n && s < e) {
        signed char c = (signed char)*s++;
        if (c >= 0) {
            int k = c + 1;
            while (k-- && s < e) {
                if (o < n)
                    d[o++] = *s;
                s++;
            }
        } else if (c != -128) {
            int k = -c + 1;
            unsigned char v = s < e ? *s++ : 0;
            while (k--)
                if (o < n)
                    d[o++] = v;
        }
    }
    while (o < n)
        d[o++] = 0;
    return s;
}

static const unsigned char *raw_row(const unsigned char *s, const unsigned char *e,
                                    unsigned char *d, long n)
{
    long k = e - s < n ? e - s : n;

    memcpy(d, s, k);
    if (k < n)
        memset(d + k, 0, n - k);
    return s + k;
}

int iff_load(const char *path, Image *im, char *err)
{
    long len, pos;
    unsigned char *buf = read_all(path, &len), *row = NULL, *rgb = NULL;
    const unsigned char *body = NULL, *s, *e;
    long bodylen = 0;
    int w = 0, h = 0, np = 0, masking = 0, comp = 0, trans = 0, pbm, ncmap = 0;
    unsigned long camg = 0;
    int y, x, p, ok = 0, ham, ehb;

    if (!buf) {
        strcpy(err, "Cannot read the file.");
        return 0;
    }
    if (len < 12 || memcmp(buf, "FORM", 4) ||
        (memcmp(buf + 8, "ILBM", 4) && memcmp(buf + 8, "PBM ", 4))) {
        strcpy(err, "Not an ILBM or PBM picture.");
        goto out;
    }
    pbm = !memcmp(buf + 8, "PBM ", 4);
    for (pos = 12; pos + 8 <= len;) {
        unsigned long cl = be32(buf + pos + 4);
        const unsigned char *c = buf + pos + 8;
        if (pos + 8 + (long)cl > len)
            cl = len - pos - 8;
        if (!memcmp(buf + pos, "BMHD", 4) && cl >= 20) {
            w = be16(c);
            h = be16(c + 2);
            np = c[8];
            masking = c[9];
            comp = c[10];
            trans = be16(c + 12);
        } else if (!memcmp(buf + pos, "CMAP", 4)) {
            int i, lownib = 1;
            ncmap = (int)(cl / 3);
            if (ncmap > 256)
                ncmap = 256;
            for (i = 0; i < ncmap; i++) {
                im->pal[i].r = c[i * 3];
                im->pal[i].g = c[i * 3 + 1];
                im->pal[i].b = c[i * 3 + 2];
                if ((c[i * 3] | c[i * 3 + 1] | c[i * 3 + 2]) & 0x0f)
                    lownib = 0;
            }
            if (lownib)             /* old 4-bit Amiga palette: widen */
                for (i = 0; i < ncmap; i++) {
                    im->pal[i].r |= im->pal[i].r >> 4;
                    im->pal[i].g |= im->pal[i].g >> 4;
                    im->pal[i].b |= im->pal[i].b >> 4;
                }
        } else if (!memcmp(buf + pos, "CAMG", 4) && cl >= 4) {
            camg = be32(c);
        } else if (!memcmp(buf + pos, "BODY", 4)) {
            body = c;
            bodylen = cl;
        }
        pos += 8 + ((cl + 1) & ~1UL);
    }
    if (!w || !h || !body) {
        strcpy(err, "Missing BMHD or BODY chunk.");
        goto out;
    }
    if (w > MAXDIM || h > MAXDIM) {
        strcpy(err, "The picture is too large.");
        goto out;
    }
    if (pbm ? np != 8 : (np < 1 || (np > 8 && np != 24))) {
        sprintf(err, "%d bitplanes are not supported.", np);
        goto out;
    }
    if (!image_alloc(im, w, h)) {
        strcpy(err, "Not enough memory.");
        goto out;
    }
    s = body;
    e = body + bodylen;
    ham = !pbm && (camg & 0x800) && (np == 6 || np == 8);
    ehb = !pbm && !ham && (camg & 0x80) && np == 6;

    if (pbm) {
        long rb = w + (w & 1);
        row = malloc(rb);
        if (!row) {
            strcpy(err, "Not enough memory.");
            goto out;
        }
        for (y = 0; y < h; y++) {
            s = comp ? unpack(s, e, row, rb) : raw_row(s, e, row, rb);
            memcpy(im->pix + (long)y * w, row, w);
            if (!progress(y, h))
                goto cancelled;
        }
        im->ncol = ncmap > 1 ? ncmap : 256;
    } else {
        long rb = ((w + 15) >> 4) * 2;
        int tp = np + (masking == 1);
        int deep = (np == 24);
        row = malloc(rb * tp);
        if (deep || ham)
            rgb = malloc((long)w * h * 3);
        if (!row || ((deep || ham) && !rgb)) {
            strcpy(err, "Not enough memory.");
            goto out;
        }
        for (y = 0; y < h; y++) {
            int cr = im->pal[0].r, cg = im->pal[0].g, cb = im->pal[0].b;
            for (p = 0; p < tp; p++)
                s = comp ? unpack(s, e, row + p * rb, rb) : raw_row(s, e, row + p * rb, rb);
            for (x = 0; x < w; x++) {
                unsigned long v = 0;
                int byte = x >> 3, bit = 0x80 >> (x & 7);
                for (p = 0; p < np; p++)
                    if (row[p * rb + byte] & bit)
                        v |= 1UL << p;
                if (deep) {
                    unsigned char *o = rgb + ((long)y * w + x) * 3;
                    o[0] = (unsigned char)v;
                    o[1] = (unsigned char)(v >> 8);
                    o[2] = (unsigned char)(v >> 16);
                } else if (ham) {
                    int sh = np - 2, ctl = (int)(v >> sh), data = (int)(v & ((1 << sh) - 1));
                    int val = np == 6 ? data * 17 : (data << 2) | (data >> 4);
                    unsigned char *o = rgb + ((long)y * w + x) * 3;
                    switch (ctl) {
                    case 0: cr = im->pal[data].r; cg = im->pal[data].g; cb = im->pal[data].b; break;
                    case 1: cb = val; break;
                    case 2: cr = val; break;
                    case 3: cg = val; break;
                    }
                    o[0] = cr; o[1] = cg; o[2] = cb;
                } else
                    im->pix[(long)y * w + x] = (unsigned char)v;
            }
            if (!progress(y, h))
                goto cancelled;
        }
        if (deep || ham) {
            if (!quant_rgb(rgb, w, h, im)) {
                strcpy(err, "Cancelled or out of memory.");
                goto out;
            }
        } else {
            im->ncol = 1 << np;
            if (ehb) {
                int i;
                for (i = 0; i < 32; i++) {
                    im->pal[32 + i].r = im->pal[i].r >> 1;
                    im->pal[32 + i].g = im->pal[i].g >> 1;
                    im->pal[32 + i].b = im->pal[i].b >> 1;
                }
            }
        }
    }
    if (masking == 2 && trans < im->ncol)
        im->transp = trans;
    ok = 1;
    goto out;
cancelled:
    strcpy(err, "Cancelled.");
out:
    free(row);
    free(rgb);
    free(buf);
    return ok;
}

/* ---------- writer ---------- */

static long pack(const unsigned char *s, long n, unsigned char *d)
{
    long i = 0, o = 0;

    while (i < n) {
        long run = 1;
        while (i + run < n && run < 128 && s[i + run] == s[i])
            run++;
        if (run >= 3) {
            d[o++] = (unsigned char)(257 - run);
            d[o++] = s[i];
            i += run;
        } else {
            long st = i, len = 0;
            while (i < n && len < 128) {
                if (i + 2 < n && s[i] == s[i + 1] && s[i] == s[i + 2])
                    break;
                i++;
                len++;
            }
            d[o++] = (unsigned char)(len - 1);
            memcpy(d + o, s + st, len);
            o += len;
        }
    }
    return o;
}

static void put32(FILE *f, unsigned long v)
{
    putc((int)(v >> 24) & 255, f);
    putc((int)(v >> 16) & 255, f);
    putc((int)(v >> 8) & 255, f);
    putc((int)v & 255, f);
}

static void put16(FILE *f, unsigned int v)
{
    putc((v >> 8) & 255, f);
    putc(v & 255, f);
}

int iff_save(const char *path, const Image *im, char *err)
{
    FILE *f;
    int np = 1, i, y, x, p;
    long rb = ((im->w + 15) >> 4) * 2, bodystart, bodylen = 0, end;
    unsigned char *plane, *enc;

    while ((1 << np) < im->ncol)
        np++;
    plane = malloc(rb);
    enc = malloc(rb * 2 + 16);
    f = fopen(path, "wb");
    if (!plane || !enc || !f) {
        strcpy(err, f ? "Not enough memory." : "Cannot create the file.");
        free(plane);
        free(enc);
        if (f)
            fclose(f);
        return 0;
    }
    fwrite("FORM", 1, 4, f);
    put32(f, 0);
    fwrite("ILBM", 1, 4, f);
    fwrite("BMHD", 1, 4, f);
    put32(f, 20);
    put16(f, im->w);
    put16(f, im->h);
    put16(f, 0);
    put16(f, 0);
    putc(np, f);
    putc(im->transp >= 0 ? 2 : 0, f);       /* masking */
    putc(1, f);                             /* ByteRun1 */
    putc(0, f);
    put16(f, im->transp >= 0 ? im->transp : 0);
    putc(10, f);
    putc(11, f);
    put16(f, im->w);
    put16(f, im->h);
    fwrite("CMAP", 1, 4, f);
    put32(f, 3L << np);
    for (i = 0; i < (1 << np); i++) {
        RGB c = i < im->ncol ? im->pal[i] : im->pal[0];
        putc(c.r, f);
        putc(c.g, f);
        putc(c.b, f);
    }
    if ((3L << np) & 1)
        putc(0, f);
    fwrite("BODY", 1, 4, f);
    put32(f, 0);
    bodystart = ftell(f);
    for (y = 0; y < im->h; y++) {
        const unsigned char *src = im->pix + (long)y * im->w;
        for (p = 0; p < np; p++) {
            long n;
            memset(plane, 0, rb);
            for (x = 0; x < im->w; x++)
                if (src[x] & (1 << p))
                    plane[x >> 3] |= 0x80 >> (x & 7);
            n = pack(plane, rb, enc);
            fwrite(enc, 1, n, f);
            bodylen += n;
        }
        if (!progress(y, im->h))
            break;
    }
    if (bodylen & 1)
        putc(0, f);
    end = ftell(f);
    fseek(f, bodystart - 4, SEEK_SET);
    put32(f, bodylen);
    fseek(f, 4, SEEK_SET);
    put32(f, end - 8);
    i = ferror(f);
    fclose(f);
    free(plane);
    free(enc);
    if (i || y < im->h) {
        strcpy(err, i ? "Write error (disk full?)." : "Cancelled.");
        return 0;
    }
    return 1;
}
