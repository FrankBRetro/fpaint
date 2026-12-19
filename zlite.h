/*
 * Copyright (c) 2026 Frank Bullen
 * SPDX-License-Identifier: MIT
 * See LICENSE for the full licence text.
 */
/* FPaint - minimal zlib-format inflate/deflate (see zlite.c) */
#ifndef ZLITE_H
#define ZLITE_H

typedef struct ZDef ZDef;
typedef void (*ZOut)(void *ctx, const unsigned char *d, long n);

unsigned long zl_crc32(unsigned long crc, const unsigned char *p, long n);

/* returns bytes produced, -1 on bad data, -2 if prog() cancelled */
long zl_inflate(const unsigned char *src, long slen, unsigned char *dst,
                long dlen, int (*prog)(long, long));

ZDef *zd_begin(ZOut out, void *ctx);
void  zd_write(ZDef *z, const unsigned char *p, long n);
void  zd_end(ZDef *z);

#endif
