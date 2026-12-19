# Copyright (c) 2026 Frank Bullen
# SPDX-License-Identifier: MIT
# See LICENSE for the full licence text.
# FPaint - build with the m68k-atari-mint cross tools, gemlib (no zlib needed).
#
#   make            68000 build, runs on every ST/STE/TT/Falcon/clone
#   make CPU=020    68020-60 + FPU build for TT, Falcon and accelerators

CROSS   ?= m68k-atari-mint-
CC      = $(CROSS)gcc
STRIP   = $(CROSS)strip

ifeq ($(CPU),020)
CPUFLAGS = -m68020-60
else
CPUFLAGS = -m68000
endif

CFLAGS  = -O2 $(CPUFLAGS) -fomit-frame-pointer -Wall
LDLIBS  = -lgem -lm

OBJS = main.o screen.o doc.o gui.o panels.o tools.o brush.o text.o \
       clip.o fileio.o quant.o fmt_iff.o fmt_png.o fmt_img.o zlite.o icons.o fprexx.o rxsdk.o

FPAINT.PRG: $(OBJS)
	$(CC) $(CFLAGS) -o $@ $(OBJS) $(LDLIBS)
	$(STRIP) $@

$(OBJS): fpaint.h rexxst.h
zlite.o fmt_png.o: zlite.h

clean:
	rm -f $(OBJS) FPAINT.PRG
