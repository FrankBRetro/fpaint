/*
 * Copyright (c) 2026 Frank Bullen
 * SPDX-License-Identifier: MIT
 * See LICENSE for the full licence text.
 */
/*
 * FPaint - PNG reader (all colour types, 1-16 bits, Adam7 interlace,
 * palette transparency) and palette PNG writer, using zlite.c.
 */
#include "fpaint.h"
#include "zlite.h"

static unsigned long be32(const unsigned char *p)
{
    return ((unsigned long)p[0] << 24) | ((unsigned long)p[1] << 16) |
           ((unsigned long)p[2] << 8) | p[3];
}

static int rd(FILE *f, void *b, long n)
{
    return fread(b, 1, n, f) == (size_t)n;
}

static int paeth(int a, int b, int c)
{
    int p = a + b - c, pa = p > a ? p - a : a - p;
    int pb = p > b ? p - b : b - p, pc = p > c ? p - c : c - p;

    if (pa <= pb && pa <= pc)
        return a;
    return pb <= pc ? b : c;
}

static int unfilter(unsigned char *row, const unsigned char *prev, long len, int bpp)
{
    int f = row[0];
    unsigned char *d = row + 1;
    long i;

    for (i = 0; i < len; i++) {
        int a = i >= bpp ? d[i - bpp] : 0;
        int b = prev ? prev[i] : 0;
        int c = (prev && i >= bpp) ? prev[i - bpp] : 0;
        switch (f) {
        case 0: break;
        case 1: d[i] = (unsigned char)(d[i] + a); break;
        case 2: d[i] = (unsigned char)(d[i] + b); break;
        case 3: d[i] = (unsigned char)(d[i] + ((a + b) >> 1)); break;
        case 4: d[i] = (unsigned char)(d[i] + paeth(a, b, c)); break;
        default: return 0;
        }
    }
    return 1;
}

static unsigned int sample(const unsigned char *d, long i, int depth)
{
    long bit;

    switch (depth) {
    case 8:  return d[i];
    case 16: return d[i * 2];                  /* keep the high byte */
    default:
        bit = i * depth;
        return (d[bit >> 3] >> (8 - depth - (bit & 7))) & ((1 << depth) - 1);
    }
}

static int inflate_prog(long done, long total)
{
    return progress(done, total * 2);
}

static const int ax0[7] = { 0, 4, 0, 2, 0, 1, 0 };
static const int ay0[7] = { 0, 0, 4, 0, 2, 0, 1 };
static const int adx[7] = { 8, 8, 4, 4, 2, 2, 1 };
static const int ady[7] = { 8, 8, 8, 4, 4, 2, 2 };

int png_load(const char *path, Image *im, char *err)
{
    FILE *f;
    unsigned char hdr[8], *idat = NULL, *raw = NULL, *rgb = NULL, alpha[256];
    long idatlen = 0, idatcap = 0, rawsize = 0, off;
    int w = 0, h = 0, depth = 0, ctype = 0, inter = 0, ch, bitspp, bpp;
    int npal = 0, ok = 0, passes, ps, direct, i;
    memset(alpha, 255, sizeof alpha);
    f = fopen(path, "rb");
    if (!f || !rd(f, hdr, 8) || memcmp(hdr + 1, "PNG", 3)) {
        strcpy(err, "Not a PNG file.");
        if (f)
            fclose(f);
        return 0;
    }
    for (;;) {
        unsigned char ch8[8];
        unsigned long len;
        if (!rd(f, ch8, 8))
            break;
        len = be32(ch8);
        if (!memcmp(ch8 + 4, "IHDR", 4) && len >= 13) {
            unsigned char b[13];
            if (!rd(f, b, 13))
                break;
            w = (int)be32(b);
            h = (int)be32(b + 4);
            depth = b[8];
            ctype = b[9];
            inter = b[12];
            fseek(f, len - 13 + 4, SEEK_CUR);
        } else if (!memcmp(ch8 + 4, "PLTE", 4)) {
            unsigned char b[768];
            npal = (int)(len / 3);
            if (npal > 256)
                npal = 256;
            if (!rd(f, b, npal * 3))
                break;
            for (i = 0; i < npal; i++) {
                im->pal[i].r = b[i * 3];
                im->pal[i].g = b[i * 3 + 1];
                im->pal[i].b = b[i * 3 + 2];
            }
            fseek(f, len - npal * 3 + 4, SEEK_CUR);
        } else if (!memcmp(ch8 + 4, "tRNS", 4) && ctype == 3 && len <= 256) {
            if (!rd(f, alpha, len))
                break;
            fseek(f, 4, SEEK_CUR);
        } else if (!memcmp(ch8 + 4, "IDAT", 4)) {
            if (idatlen + (long)len > idatcap) {
                unsigned char *n;
                idatcap = (idatlen + len) * 2 + 4096;
                n = realloc(idat, idatcap);
                if (!n) {
                    strcpy(err, "Not enough memory.");
                    goto out;
                }
                idat = n;
            }
            if (!rd(f, idat + idatlen, len))
                break;
            idatlen += len;
            fseek(f, 4, SEEK_CUR);
        } else if (!memcmp(ch8 + 4, "IEND", 4)) {
            break;
        } else
            fseek(f, len + 4, SEEK_CUR);
    }
    if (!w || !h || !idat) {
        strcpy(err, "Damaged PNG file.");
        goto out;
    }
    if (w > MAXDIM || h > MAXDIM) {
        strcpy(err, "The picture is too large.");
        goto out;
    }
    switch (ctype) {
    case 0: ch = 1; break;
    case 2: ch = 3; break;
    case 3: ch = 1; break;
    case 4: ch = 2; break;
    case 6: ch = 4; break;
    default:
        strcpy(err, "Unknown PNG colour type.");
        goto out;
    }
    bitspp = depth * ch;
    bpp = (bitspp + 7) / 8;
    passes = inter ? 7 : 1;
    for (ps = 0; ps < passes; ps++) {
        int x0 = inter ? ax0[ps] : 0, y0 = inter ? ay0[ps] : 0;
        int dx = inter ? adx[ps] : 1, dy = inter ? ady[ps] : 1;
        long pw = (w - x0 + dx - 1) / dx, ph = (h - y0 + dy - 1) / dy;
        if (pw > 0 && ph > 0)
            rawsize += ph * (1 + (pw * bitspp + 7) / 8);
    }
    raw = malloc(rawsize);
    if (!raw || !image_alloc(im, w, h)) {
        strcpy(err, "Not enough memory.");
        goto out;
    }

    {
        long got = zl_inflate(idat, idatlen, raw, rawsize, inflate_prog);
        if (got == -2) {
            strcpy(err, "Cancelled.");
            goto out;
        }
        if (got < rawsize) {
            strcpy(err, "Damaged PNG data.");
            goto out;
        }
    }

    /* indexed results stay indexed; everything else goes through RGB */
    direct = (ctype == 3) || (ctype == 0);
    if (ctype == 0) {
        int n = depth == 16 ? 256 : 1 << depth;
        for (i = 0; i < n; i++)
            im->pal[i].r = im->pal[i].g = im->pal[i].b =
                (unsigned char)(n > 1 ? (long)i * 255 / (n - 1) : 0);
        im->ncol = n;
    } else if (ctype == 3) {
        im->ncol = npal ? npal : 1 << depth;
        for (i = 0; i < npal; i++)
            if (alpha[i] == 0) {
                im->transp = i;
                break;
            }
    } else {
        rgb = malloc((long)w * h * 3);
        if (!rgb) {
            strcpy(err, "Not enough memory.");
            goto out;
        }
    }

    off = 0;
    for (ps = 0; ps < passes; ps++) {
        int x0 = inter ? ax0[ps] : 0, y0 = inter ? ay0[ps] : 0;
        int dx = inter ? adx[ps] : 1, dy = inter ? ady[ps] : 1;
        long pw = (w - x0 + dx - 1) / dx, ph = (h - y0 + dy - 1) / dy, rl, r;
        unsigned char *prev = NULL;
        if (pw <= 0 || ph <= 0)
            continue;
        rl = (pw * bitspp + 7) / 8;
        for (r = 0; r < ph; r++) {
            unsigned char *row = raw + off;
            long y = y0 + r * dy, k;
            if (!unfilter(row, prev, rl, bpp)) {
                strcpy(err, "Damaged PNG filter data.");
                goto out;
            }
            prev = row + 1;
            off += rl + 1;
            for (k = 0; k < pw; k++) {
                long x = x0 + k * dx, pi = y * w + x;
                if (direct) {
                    im->pix[pi] = (unsigned char)sample(prev, k, depth);
                } else {
                    unsigned int s[4], a = 255;
                    int c;
                    unsigned char *o = rgb + pi * 3;
                    for (c = 0; c < ch; c++)
                        s[c] = sample(prev, k * ch + c, depth);
                    if (ch == 2 || ch == 4)
                        a = s[ch - 1];
                    if (ch <= 2)
                        s[1] = s[2] = s[0];
                    for (c = 0; c < 3; c++)          /* blend onto white */
                        o[c] = (unsigned char)((s[c] * a + 255 * (255 - a)) / 255);
                }
            }
            if (!progress(rawsize + off, rawsize * 2)) {
                strcpy(err, "Cancelled.");
                goto out;
            }
        }
    }
    if (!direct && !quant_rgb(rgb, w, h, im)) {
        strcpy(err, "Cancelled or out of memory.");
        goto out;
    }
    ok = 1;
out:
    if (f)
        fclose(f);
    free(idat);
    free(raw);
    free(rgb);
    return ok;
}

/* ---------- writer ---------- */

static void w32(unsigned char *p, unsigned long v)
{
    p[0] = (unsigned char)(v >> 24);
    p[1] = (unsigned char)(v >> 16);
    p[2] = (unsigned char)(v >> 8);
    p[3] = (unsigned char)v;
}

static void chunk(FILE *f, const char *type, const unsigned char *data, unsigned long len)
{
    unsigned char b[4];
    unsigned long crc;

    w32(b, len);
    fwrite(b, 1, 4, f);
    fwrite(type, 1, 4, f);
    if (len)
        fwrite(data, 1, len, f);
    crc = zl_crc32(0L, (const unsigned char *)type, 4);
    if (len)
        crc = zl_crc32(crc, data, len);
    w32(b, crc);
    fwrite(b, 1, 4, f);
}

static void idat_out(void *ctx, const unsigned char *d, long n)
{
    chunk((FILE *)ctx, "IDAT", d, n);
}

int png_save(const char *path, const Image *im, char *err)
{
    static const unsigned char sig[8] = { 137, 80, 78, 71, 13, 10, 26, 10 };
    FILE *f;
    unsigned char ihdr[13], plte[768], trns[256], *row;
    int depth = im->ncol <= 2 ? 1 : im->ncol <= 4 ? 2 : im->ncol <= 16 ? 4 : 8;
    long rl = ((long)im->w * depth + 7) / 8;
    int i, y, x, fail = 0;
    ZDef *zd;

    row = malloc(rl + 1);
    f = fopen(path, "wb");
    if (!row || !f) {
        strcpy(err, f ? "Not enough memory." : "Cannot create the file.");
        free(row);
        if (f)
            fclose(f);
        return 0;
    }
    fwrite(sig, 1, 8, f);
    w32(ihdr, im->w);
    w32(ihdr + 4, im->h);
    ihdr[8] = (unsigned char)depth;
    ihdr[9] = 3;
    ihdr[10] = ihdr[11] = ihdr[12] = 0;
    chunk(f, "IHDR", ihdr, 13);
    for (i = 0; i < im->ncol; i++) {
        plte[i * 3] = im->pal[i].r;
        plte[i * 3 + 1] = im->pal[i].g;
        plte[i * 3 + 2] = im->pal[i].b;
    }
    chunk(f, "PLTE", plte, im->ncol * 3);
    if (im->transp >= 0 && im->transp < im->ncol) {
        memset(trns, 255, sizeof trns);
        trns[im->transp] = 0;
        chunk(f, "tRNS", trns, im->transp + 1);
    }

    zd = zd_begin(idat_out, f);
    if (!zd)
        fail = 1;
    for (y = 0; y < im->h && !fail; y++) {
        const unsigned char *s = im->pix + (long)y * im->w;
        row[0] = 0;
        if (depth == 8)
            memcpy(row + 1, s, im->w);
        else {
            memset(row + 1, 0, rl);
            for (x = 0; x < im->w; x++) {
                long bit = (long)x * depth;
                row[1 + (bit >> 3)] |= s[x] << (8 - depth - (bit & 7));
            }
        }
        zd_write(zd, row, rl + 1);
        if (!progress(y, im->h))
            fail = 1;
    }
    if (zd)
        zd_end(zd);
    chunk(f, "IEND", NULL, 0);
    i = ferror(f);
    fclose(f);
    free(row);
    if (fail || i) {
        strcpy(err, i ? "Write error (disk full?)." : "Cancelled.");
        return 0;
    }
    return 1;
}
