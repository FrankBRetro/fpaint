# FPaint 0.3

The first release of FPaint, a GEM paint program for TOS, MultiTOS and
MiNT. It is an early version: it works, but it still needs a lot of work.

- Any resolution and colour depth: monochrome, 4, 16 and 256 colours,
  and 15/16/24/32-bit true colour.
- Uses the system palette and leaves the hardware palette alone unless
  asked.
- Loads and saves IFF, PNG and (X)IMG; GDOS fonts for text;
  DPaint-style brushes with perspective.
- A STREX port, `FPAINT.1`, for scripts: drawing (`PLOT` and more), text,
  loading and saving (needs STREX's `REXXD.PRG`; without it there is no
  port). `STREX\` has example scripts, among them a spirograph.
