/*
 * Copyright (c) 2026 Frank Bullen
 * SPDX-License-Identifier: MIT
 * See LICENSE for the full licence text.
 */
/*
 * FPaint - small self-contained zlib replacement for PNG:
 * inflate (stored, fixed and dynamic Huffman blocks), a streaming
 * deflate (LZ77 + fixed Huffman), CRC-32 and Adler-32.
 * Removes the need for a zlib port in the MiNT toolchain.
 */
#include "fpaint.h"
#include "zlite.h"

/* ======================= checksums ======================= */

static unsigned long crctab[256];
static int crc_ready;

unsigned long zl_crc32(unsigned long crc, const unsigned char *p, long n)
{
    if (!crc_ready) {
        unsigned long c;
        int i, k;
        for (i = 0; i < 256; i++) {
            c = (unsigned long)i;
            for (k = 0; k < 8; k++)
                c = (c & 1) ? 0xEDB88320UL ^ (c >> 1) : c >> 1;
            crctab[i] = c;
        }
        crc_ready = 1;
    }
    crc ^= 0xFFFFFFFFUL;
    while (n-- > 0)
        crc = crctab[(crc ^ *p++) & 0xff] ^ (crc >> 8);
    return crc ^ 0xFFFFFFFFUL;
}

static unsigned long adler32(unsigned long a, const unsigned char *p, long n)
{
    unsigned long s1 = a & 0xffff, s2 = (a >> 16) & 0xffff;

    while (n > 0) {
        long k = n < 3800 ? n : 3800;
        n -= k;
        while (k--) {
            s1 += *p++;
            s2 += s1;
        }
        s1 %= 65521UL;
        s2 %= 65521UL;
    }
    return (s2 << 16) | s1;
}

/* ======================= shared tables ======================= */

static const unsigned short lbase[29] = {
    3, 4, 5, 6, 7, 8, 9, 10, 11, 13, 15, 17, 19, 23, 27, 31,
    35, 43, 51, 59, 67, 83, 99, 115, 131, 163, 195, 227, 258 };
static const unsigned char lext[29] = {
    0, 0, 0, 0, 0, 0, 0, 0, 1, 1, 1, 1, 2, 2, 2, 2,
    3, 3, 3, 3, 4, 4, 4, 4, 5, 5, 5, 5, 0 };
static const unsigned short dbase[30] = {
    1, 2, 3, 4, 5, 7, 9, 13, 17, 25, 33, 49, 65, 97, 129, 193,
    257, 385, 513, 769, 1025, 1537, 2049, 3073, 4097, 6145,
    8193, 12289, 16385, 24577 };
static const unsigned char dext[30] = {
    0, 0, 0, 0, 1, 1, 2, 2, 3, 3, 4, 4, 5, 5, 6, 6,
    7, 7, 8, 8, 9, 9, 10, 10, 11, 11, 12, 12, 13, 13 };

/* ======================= inflate ======================= */

typedef struct {
    const unsigned char *s, *e;
    unsigned long bb;
    int bc, err;
    unsigned char *d;
    long dlen, dpos;
} ZIn;

typedef struct {
    short count[16];
    short sym[288];
} Huff;

static int bits(ZIn *z, int n)
{
    long v;

    while (z->bc < n) {
        if (z->s < z->e)
            z->bb |= (unsigned long)*z->s++ << z->bc;
        else
            z->err = 1;
        z->bc += 8;
    }
    v = (long)(z->bb & ((1UL << n) - 1));
    z->bb >>= n;
    z->bc -= n;
    return (int)v;
}

static int decode(ZIn *z, const Huff *h)
{
    int code = 0, first = 0, index = 0, len, count;

    for (len = 1; len < 16; len++) {
        code |= bits(z, 1);
        count = h->count[len];
        if (code - count < first)
            return h->sym[index + (code - first)];
        index += count;
        first += count;
        first <<= 1;
        code <<= 1;
    }
    z->err = 1;
    return -1;
}

static void build(Huff *h, const unsigned char *len, int n)
{
    short offs[16];
    int i;

    for (i = 0; i < 16; i++)
        h->count[i] = 0;
    for (i = 0; i < n; i++)
        h->count[len[i]]++;
    h->count[0] = 0;
    offs[1] = 0;
    for (i = 1; i < 15; i++)
        offs[i + 1] = offs[i] + h->count[i];
    for (i = 0; i < n; i++)
        if (len[i])
            h->sym[offs[len[i]]++] = (short)i;
}

static void out_byte(ZIn *z, unsigned char c)
{
    if (z->dpos < z->dlen)
        z->d[z->dpos] = c;
    z->dpos++;
}

static int codes(ZIn *z, const Huff *lit, const Huff *dist)
{
    int sym;

    for (;;) {
        sym = decode(z, lit);
        if (z->err || sym < 0)
            return 0;
        if (sym < 256)
            out_byte(z, (unsigned char)sym);
        else if (sym == 256)
            return 1;
        else {
            int len, d;
            long from;
            sym -= 257;
            if (sym >= 29)
                return 0;
            len = lbase[sym] + bits(z, lext[sym]);
            sym = decode(z, dist);
            if (sym < 0 || sym >= 30)
                return 0;
            d = dbase[sym] + bits(z, dext[sym]);
            from = z->dpos - d;
            if (from < 0)
                return 0;
            while (len--) {
                out_byte(z, from < z->dlen ? z->d[from] : 0);
                from++;
            }
        }
        if (z->err)
            return 0;
    }
}

static int dynamic(ZIn *z)
{
    static const unsigned char order[19] = {
        16, 17, 18, 0, 8, 7, 9, 6, 10, 5, 11, 4, 12, 3, 13, 2, 14, 1, 15 };
    unsigned char len[320];
    Huff lc, lit, dist;
    int nlen, ndist, ncode, i, idx;

    nlen = bits(z, 5) + 257;
    ndist = bits(z, 5) + 1;
    ncode = bits(z, 4) + 4;
    if (nlen > 286 || ndist > 30)
        return 0;
    memset(len, 0, sizeof len);
    for (i = 0; i < ncode; i++)
        len[order[i]] = (unsigned char)bits(z, 3);
    build(&lc, len, 19);
    idx = 0;
    while (idx < nlen + ndist) {
        int sym = decode(z, &lc), rep, v = 0;
        if (sym < 0 || z->err)
            return 0;
        if (sym < 16) {
            len[idx++] = (unsigned char)sym;
            continue;
        }
        if (sym == 16) {
            if (!idx)
                return 0;
            v = len[idx - 1];
            rep = 3 + bits(z, 2);
        } else if (sym == 17)
            rep = 3 + bits(z, 3);
        else
            rep = 11 + bits(z, 7);
        if (idx + rep > nlen + ndist)
            return 0;
        while (rep--)
            len[idx++] = (unsigned char)v;
    }
    build(&lit, len, nlen);
    build(&dist, len + nlen, ndist);
    return codes(z, &lit, &dist);
}

static int fixed(ZIn *z)
{
    static Huff lit, dist;
    static int ready;

    if (!ready) {
        unsigned char len[288];
        int i;
        for (i = 0; i < 144; i++) len[i] = 8;
        for (; i < 256; i++) len[i] = 9;
        for (; i < 280; i++) len[i] = 7;
        for (; i < 288; i++) len[i] = 8;
        build(&lit, len, 288);
        for (i = 0; i < 30; i++) len[i] = 5;
        build(&dist, len, 30);
        ready = 1;
    }
    return codes(z, &lit, &dist);
}

static int stored(ZIn *z)
{
    unsigned int n, nn;

    z->bb = 0;
    z->bc = 0;
    if (z->e - z->s < 4)
        return 0;
    n = z->s[0] | (z->s[1] << 8);
    nn = z->s[2] | (z->s[3] << 8);
    z->s += 4;
    if ((n ^ 0xffff) != nn || z->e - z->s < (long)n)
        return 0;
    while (n--)
        out_byte(z, *z->s++);
    return 1;
}

long zl_inflate(const unsigned char *src, long slen, unsigned char *dst,
                long dlen, int (*prog)(long, long))
{
    ZIn z;
    int last, type, ok;

    if (slen < 2 || (src[0] & 0x0f) != 8 || ((src[0] << 8) | src[1]) % 31)
        return -1;
    memset(&z, 0, sizeof z);
    z.s = src + 2;
    z.e = src + slen;
    z.d = dst;
    z.dlen = dlen;
    do {
        last = bits(&z, 1);
        type = bits(&z, 2);
        if (type == 0)
            ok = stored(&z);
        else if (type == 1)
            ok = fixed(&z);
        else if (type == 2)
            ok = dynamic(&z);
        else
            ok = 0;
        if (!ok || z.err)
            return -1;
        if (prog && !prog(z.dpos < dlen ? z.dpos : dlen, dlen))
            return -2;
    } while (!last);
    return z.dpos;
}

/* ======================= deflate ======================= */

#define WSIZE  32768L
#define HBITS  13
#define HSIZE  (1 << HBITS)
#define OBUF   32768

struct ZDef {
    unsigned char win[2 * WSIZE];
    long head[HSIZE];
    long fill;                  /* bytes waiting in win[WSIZE..] */
    unsigned char obuf[OBUF];
    long olen;
    unsigned long bb;
    int bc;
    unsigned long adler;
    ZOut out;
    void *ctx;
};

static void flush_out(ZDef *z)
{
    if (z->olen) {
        z->out(z->ctx, z->obuf, z->olen);
        z->olen = 0;
    }
}

static void put_byte(ZDef *z, unsigned char c)
{
    z->obuf[z->olen++] = c;
    if (z->olen == OBUF)
        flush_out(z);
}

static void putbits(ZDef *z, unsigned long v, int n)
{
    z->bb |= v << z->bc;
    z->bc += n;
    while (z->bc >= 8) {
        put_byte(z, (unsigned char)z->bb);
        z->bb >>= 8;
        z->bc -= 8;
    }
}

static void puthuff(ZDef *z, unsigned int code, int n)
{
    unsigned int r = 0;
    int i;

    for (i = 0; i < n; i++)
        r |= ((code >> i) & 1) << (n - 1 - i);
    putbits(z, r, n);
}

static void put_lit(ZDef *z, int sym)
{
    if (sym < 144)
        puthuff(z, 0x30 + sym, 8);
    else if (sym < 256)
        puthuff(z, 0x190 + sym - 144, 9);
    else if (sym < 280)
        puthuff(z, sym - 256, 7);
    else
        puthuff(z, 0xC0 + sym - 280, 8);
}

static void put_match(ZDef *z, int len, int dist)
{
    int c;

    for (c = 28; lbase[c] > len; c--)
        ;
    put_lit(z, 257 + c);
    if (lext[c])
        putbits(z, len - lbase[c], lext[c]);
    for (c = 29; dbase[c] > dist; c--)
        ;
    puthuff(z, c, 5);
    if (dext[c])
        putbits(z, dist - dbase[c], dext[c]);
}

static unsigned int hash3(const unsigned char *p)
{
    return ((p[0] << 10) ^ (p[1] << 5) ^ p[2]) & (HSIZE - 1);
}

static void compress_block(ZDef *z, int final)
{
    long i = WSIZE, end = WSIZE + z->fill, k;

    putbits(z, final ? 1 : 0, 1);
    putbits(z, 1, 2);                       /* fixed Huffman */
    while (i < end) {
        int best = 0;
        long dist = 0;
        if (end - i >= 3) {
            unsigned int h = hash3(z->win + i);
            long cand = z->head[h];
            z->head[h] = i;
            if (cand >= 0 && i - cand <= WSIZE) {
                long max = end - i < 258 ? end - i : 258, len = 0;
                while (len < max && z->win[cand + len] == z->win[i + len])
                    len++;
                if (len >= 3) {
                    best = (int)len;
                    dist = i - cand;
                }
            }
        }
        if (best) {
            put_match(z, best, (int)dist);
            for (k = 1; k < best; k++)
                if (i + k + 2 < end)
                    z->head[hash3(z->win + i + k)] = i + k;
            i += best;
        } else {
            put_lit(z, z->win[i]);
            i++;
        }
    }
    put_lit(z, 256);
    /* slide the window: this block becomes history */
    memmove(z->win, z->win + WSIZE, WSIZE);
    for (k = 0; k < HSIZE; k++)
        z->head[k] = z->head[k] >= WSIZE ? z->head[k] - WSIZE : -1;
    z->fill = 0;
}

ZDef *zd_begin(ZOut out, void *ctx)
{
    ZDef *z = malloc(sizeof(ZDef));
    long k;

    if (!z)
        return NULL;
    memset(z->win, 0, sizeof z->win);
    for (k = 0; k < HSIZE; k++)
        z->head[k] = -1;
    z->fill = 0;
    z->olen = 0;
    z->bb = 0;
    z->bc = 0;
    z->adler = 1;
    z->out = out;
    z->ctx = ctx;
    put_byte(z, 0x78);
    put_byte(z, 0x01);
    return z;
}

void zd_write(ZDef *z, const unsigned char *p, long n)
{
    z->adler = adler32(z->adler, p, n);
    while (n > 0) {
        long k = WSIZE - z->fill;
        if (k > n)
            k = n;
        memcpy(z->win + WSIZE + z->fill, p, k);
        z->fill += k;
        p += k;
        n -= k;
        if (z->fill == WSIZE)
            compress_block(z, 0);
    }
}

void zd_end(ZDef *z)
{
    compress_block(z, 1);
    if (z->bc)
        putbits(z, 0, 8 - z->bc);
    put_byte(z, (unsigned char)(z->adler >> 24));
    put_byte(z, (unsigned char)(z->adler >> 16));
    put_byte(z, (unsigned char)(z->adler >> 8));
    put_byte(z, (unsigned char)z->adler);
    flush_out(z);
    free(z);
}
