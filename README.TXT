FPaint 0.3 - a GEM paint program for TOS, MultiTOS and MiNT
==============================================================

BUILDING
--------
Needs the m68k-atari-mint cross toolchain with gemlib (0.43 or later,
for the *_grect and EdDI bindings). zlib is NOT needed: FPaint has
its own PNG compression code (zlite.c).

    make              68000 build for every machine
    make CPU=020      68020-60 build for TT / Falcon / accelerators

Run FPAINT.PRG (or install it as an application so the desktop can pass
pictures to it, by double-click or VA_START drag and drop).

SCREENS
-------
Works in any resolution and colour depth:
  * 1 plane mono (pictures are ordered-dithered for display)
  * 2, 4 and 8 bitplanes (ST, STE, TT, Falcon), through VDI standard
    format and vr_trnfm, so any planar layout is handled
  * 8-bit packed pixels on graphics cards (needs EdDI, e.g. NVDI)
  * 15/16/24/32-bit true colour; the pixel layout comes from EdDI
    vq_scrninfo, otherwise Falcon RGB565 is assumed

PALETTES AND MULTITASKING
-------------------------
FPaint uses the system palette and never changes the hardware palette
unless you ask it to. New pictures start with the system colours.
Pictures loaded with their own palette are shown with the nearest
system colours.

Switch on "Use picture palette" in the Palette window to see a
picture's true colours. The active picture's palette is then loaded
while one of FPaint's windows is on top, and the system palette is put
back as soon as another program or the desktop comes to the front.
Editing a colour with the R G B sliders switches this on for you, since
the change would otherwise not be visible. On true-colour and mono
screens the switch is greyed out, as there is no palette to change.

All tool windows and dialogs are ordinary non-modal windows; tool
windows accept clicks without being topped. Lengthy jobs (loading,
saving, colour reduction, perspective, printing) show a progress window
with a Cancel button and keep every window redrawn. The busy bee is
shown only while the pointer is over a paint window. AP_TERM, iconify
(AES 4.1) and VA_START are supported.
After saving a picture or brush, or copying to the clipboard, FPaint
tells the desktop (SH_WDRAW) so its windows show the new file.

The file selector (fsel_exinput) is the system's and is modal to
FPaint only, as in every GEM program.

FILE FORMATS
------------
Load: IFF ILBM (1-8 planes, EHB, HAM6, HAM8, 24-bit), IFF PBM,
      PNG (every colour type and depth, interlaced, palette transparency),
      GEM IMG (1-8 planes, XIMG palettes).
      True-colour pictures are reduced to 256 colours (exactly, when
      they have 256 colours or fewer).
Save: chosen by extension - .IFF/.LBM (ILBM, ByteRun1), .PNG, .IMG
      (XIMG). No extension saves as IFF.

GDOS
----
Fonts are loaded the first time the Text window or Text tool is used,
so FPaint starts quickly even with many fonts installed. With GDOS, FontGDOS, SpeedoGDOS or NVDI loaded, all fonts appear in the
Text window. Text is rasterised off-screen with EdDI where available,
otherwise drawn briefly inside the paint window and read back.
File > Print sends the picture (dithered) to the device 21 printer
driver through v_bit_image.

TOOLS (Tools window icons or keys)
----------------------------------
  s Dot      d Draw (freehand)   v Line      r Rect     R Box (filled)
  e Oval     E Disc (filled)     f Fill      a Airbrush t Text
  , Pick colour                  b Brush (pick up a brush)

Left button paints with the foreground colour or brush, right button
with the background colour. Right-dragging with the Brush tool cuts.

Modes (F1-F3): Matte (brush, background transparent), Color (brush
shape in the current colour), Replace (whole brush rectangle).

Brushes:  .  built-in brush   + / -  size   x / y  flip   z rotate 90
          h / H  halve/double   p  perspective window
Perspective rotates the custom brush about X, Y and Z and projects it
with the given depth, like Deluxe Paint. Apply always works from the
brush you picked up, so you can keep adjusting; Reset restores it.

Palette: click a colour (left = foreground, right = background), edit
it live with the R G B sliders, Spread makes a ramp between the two,
Swap exchanges them.  [ ] step the foreground colour.

View: > zoom in, < zoom out, = actual size (1:1 to 16:1 per window),
cursor keys scroll.  Undo / u / ^Z undoes (and redoes) the last change.

Clipboard: Copy and Cut write SCRAP.IMG to the GEM clipboard; Paste
reads SCRAP.IMG, SCRAP.IFF or SCRAP.PNG as a brush.

STREX SCRIPTING
---------------
FPaint 0.3 has a STREX port, FPAINT.1 (STREX is the Atari's ARexx), when
STREX's REXXD.PRG runs under MiNT (MultiTOS, XaAES), MagiC or Geneva. On
plain TOS FPaint runs as before, without it; STREX=OFF in the environment
turns it off anywhere. Return codes are ARexx's: 0 done, 5 not possible
now, 10 failed, 20 unknown command.

Drawing commands work on the script's picture: the one NEW or OPEN made
last, else the active one. Coordinates are pixels from the top left
corner; points outside the picture are left out. Each drawing command is
shown at once, unless UPDATE OFF holds that back until UPDATE ON.

  NEW w h [colours]        a new picture (2-256 colours, default 16);
                           RESULT "w h colours"
  OPEN file                an IFF, PNG or IMG picture
  SAVE [file]              saves it: IFF, PNG or IMG by the name's ending
  CLOSE [FORCE]            closes it (FORCE: without asking to save)
  INFO                     RESULT "w h colours"
  PEN n                    the colour to draw with; RESULT the old one
  RGB n r g b              sets colour n (0-255 each)
  CLEAR [n]                fills the picture with colour n (default 0)
  PLOT x y [x y ...]       pixels, one or many in one command
  LINE x1 y1 x2 y2 [...]   a line, or joined lines through more points
  BOX x1 y1 x2 y2 [FILL]   a rectangle
  CIRCLE x y r [FILL]      a circle
  TEXT x y [STIPPLE] text  text in the pen's colour, top left at x y, with
                           the text tool (the Text window's font and
                           size); STIPPLE: every other pixel, a watermark
  TEXTSIZE text            RESULT "w h": how big TEXT would make it
  FONT [name | n]          the Text window's font (a name's start does);
                           RESULT its name
  FONTSIZE [points]        its size; RESULT the size
  NEAREST r g b            RESULT the colour number closest to r g b
  UPDATE ON | OFF          show each drawing command at once, or not
  SNAPSHOT, UNDO           what UNDO goes back to; Edit > Undo
  ACTIVATE, VERSION, QUIT [FORCE]

SPIRO.REX (in STREX\) draws a spirograph, worked out in REXX and plotted
a pixel at a time, and saves it:  RX SPIRO C:\SPIRO.IMG

LONG FILE NAMES
---------------
FPaint tells the AES it can take long file names, so with an AES that
supports them (the new EmuTOS-based AES with SpriNT) the file selector
returns names such as "My first picture.png". Long names are shortened
with "..." in window titles and messages. When you type a name without
an extension, FPaint adds .iff on a drive that takes long names, and on
a TOS (8.3) drive cuts the name to 8 characters and adds .IFF. Names
with spaces passed by the desktop (ARGV or VA_START) open correctly.
Older AESes ignore the request and FPaint gets 8.3 names as before.

LICENCE
-------
FPaint is free software under the MIT licence; see LICENSE.
Copyright (c) 2026 Frank Bullen.
