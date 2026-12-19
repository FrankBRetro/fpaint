/*
 * Copyright (c) 2026 Frank Bullen
 * SPDX-License-Identifier: MIT
 * See LICENSE for the full licence text.
 */
/*
 * FPaint - colour reduction: weighted median cut, used for true-colour
 * imports and for showing 256-colour pictures on screens with fewer pens.
 */
#include "fpaint.h"

typedef struct { unsigned char c[3]; unsigned long w; } QEnt;
static int q_axis;

static int qcmp(const void *a, const void *b)
{
    return ((const QEnt *)a)->c[q_axis] - ((const QEnt *)b)->c[q_axis];
}

int mc_quantise(const RGB *cols, const unsigned long *wts, int n,
                RGB *out, int maxout)
{
    QEnt *e;
    int *lo, *hi, nb = 1, m = 0, i, b;

    e = malloc((long)n * sizeof(QEnt));
    lo = malloc(maxout * sizeof(int));
    hi = malloc(maxout * sizeof(int));
    if (!e || !lo || !hi) {
        free(e); free(lo); free(hi);
        for (i = 0; i < n && i < maxout; i++)
            out[i] = cols[i];
        return i;
    }
    for (i = 0; i < n; i++)
        if (!wts || wts[i]) {
            e[m].c[0] = cols[i].r;
            e[m].c[1] = cols[i].g;
            e[m].c[2] = cols[i].b;
            e[m].w = wts ? wts[i] : 1;
            m++;
        }
    if (m == 0) {
        free(e); free(lo); free(hi);
        out[0].r = out[0].g = out[0].b = 0;
        return 1;
    }
    lo[0] = 0;
    hi[0] = m;
    while (nb < maxout) {
        int best = -1, bestr = 0, bestax = 0;
        for (b = 0; b < nb; b++) {
            int mn[3] = { 255, 255, 255 }, mx[3] = { 0, 0, 0 }, k, a;
            if (hi[b] - lo[b] < 2)
                continue;
            for (k = lo[b]; k < hi[b]; k++)
                for (a = 0; a < 3; a++) {
                    if (e[k].c[a] < mn[a]) mn[a] = e[k].c[a];
                    if (e[k].c[a] > mx[a]) mx[a] = e[k].c[a];
                }
            for (a = 0; a < 3; a++) {
                int r = (mx[a] - mn[a]) * (a == 1 ? 5 : 4);  /* favour green */
                if (r > bestr) {
                    bestr = r;
                    best = b;
                    bestax = a;
                }
            }
        }
        if (best < 0)
            break;
        {
            unsigned long tot = 0, acc = 0;
            int k, s;
            q_axis = bestax;
            qsort(e + lo[best], hi[best] - lo[best], sizeof(QEnt), qcmp);
            for (k = lo[best]; k < hi[best]; k++)
                tot += e[k].w;
            s = lo[best] + 1;
            for (k = lo[best]; k < hi[best] - 1; k++) {
                acc += e[k].w;
                if (acc >= tot / 2) {
                    s = k + 1;
                    break;
                }
            }
            lo[nb] = s;
            hi[nb] = hi[best];
            hi[best] = s;
            nb++;
        }
    }
    for (b = 0; b < nb; b++) {
        double sr = 0, sg = 0, sb = 0, sw = 0;
        int k;
        for (k = lo[b]; k < hi[b]; k++) {
            sr += (double)e[k].c[0] * e[k].w;
            sg += (double)e[k].c[1] * e[k].w;
            sb += (double)e[k].c[2] * e[k].w;
            sw += e[k].w;
        }
        out[b].r = (unsigned char)(sr / sw + 0.5);
        out[b].g = (unsigned char)(sg / sw + 0.5);
        out[b].b = (unsigned char)(sb / sw + 0.5);
    }
    free(e); free(lo); free(hi);
    return nb;
}

#define HSIZE 1024

/* Convert a 24-bit RGB buffer into a palettised picture (<= 256 colours). */
int quant_rgb(const unsigned char *rgb, int w, int h, Image *im)
{
    unsigned long key[HSIZE];
    short idx[HSIZE];
    long i, n = (long)w * h;
    int ncol = 0, exact = 1, y;

    if (!im->pix && !image_alloc(im, w, h))
        return 0;

    /* pass 1: are there 256 colours or fewer? then keep them exactly */
    for (i = 0; i < HSIZE; i++)
        idx[i] = -1;
    for (y = 0; y < h && exact; y++) {
        const unsigned char *p = rgb + (long)y * w * 3;
        int x;
        for (x = 0; x < w; x++, p += 3) {
            unsigned long k = ((unsigned long)p[0] << 16) | (p[1] << 8) | p[2];
            unsigned int hh = (unsigned int)((k * 2654435761UL) >> 22) & (HSIZE - 1);
            while (idx[hh] >= 0 && key[hh] != k)
                hh = (hh + 1) & (HSIZE - 1);
            if (idx[hh] < 0) {
                if (ncol == 256) {
                    exact = 0;
                    break;
                }
                key[hh] = k;
                idx[hh] = (short)ncol;
                im->pal[ncol].r = p[0];
                im->pal[ncol].g = p[1];
                im->pal[ncol].b = p[2];
                ncol++;
            }
            im->pix[(long)y * w + x] = (unsigned char)idx[hh];
        }
        if (!progress(y, h * 2L))
            return 0;
    }
    if (exact) {
        im->ncol = ncol < 2 ? 2 : ncol;
        return 1;
    }

    /* pass 2: median cut over a 15-bit histogram */
    {
        unsigned long *hist = calloc(32768L, sizeof(unsigned long));
        short *map = malloc(32768L * sizeof(short));
        RGB *cols = malloc(32768L * sizeof(RGB));
        unsigned long *wts = malloc(32768L * sizeof(unsigned long));
        int m = 0;

        if (!hist || !map || !cols || !wts) {
            free(hist); free(map); free(cols); free(wts);
            return 0;
        }
        for (i = 0; i < n; i++) {
            const unsigned char *p = rgb + i * 3;
            hist[((p[0] >> 3) << 10) | ((p[1] >> 3) << 5) | (p[2] >> 3)]++;
        }
        for (i = 0; i < 32768L; i++) {
            map[i] = -1;
            if (hist[i]) {
                int r = (int)(i >> 10), g = (int)(i >> 5) & 31, b = (int)i & 31;
                cols[m].r = (unsigned char)((r << 3) | (r >> 2));
                cols[m].g = (unsigned char)((g << 3) | (g >> 2));
                cols[m].b = (unsigned char)((b << 3) | (b >> 2));
                wts[m] = hist[i];
                m++;
            }
        }
        im->ncol = mc_quantise(cols, wts, m, im->pal, 256);
        if (im->ncol < 2)
            im->ncol = 2;
        for (y = 0; y < h; y++) {
            const unsigned char *p = rgb + (long)y * w * 3;
            int x;
            for (x = 0; x < w; x++, p += 3) {
                int k = ((p[0] >> 3) << 10) | ((p[1] >> 3) << 5) | (p[2] >> 3);
                if (map[k] < 0)
                    map[k] = (short)nearest(im->pal, im->ncol, p[0], p[1], p[2]);
                im->pix[(long)y * w + x] = (unsigned char)map[k];
            }
            if (!progress(h + y, h * 2L)) {
                free(hist); free(map); free(cols); free(wts);
                return 0;
            }
        }
        free(hist); free(map); free(cols); free(wts);
    }
    return 1;
}
