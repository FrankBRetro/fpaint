/* SPIRO.REX - a spirograph in FPaint, worked out in REXX and plotted a
   pixel at a time, a new colour for each turn; saved as file.
     RX SPIRO C:\SPIRO.IMG [R r d] [size]
   R: the ring's teeth, r: the wheel's, d: the pen's distance from the
   wheel's centre.  Try 96 60 54, 105 30 50, 75 45 40.                  */
parse arg out bigr smallr pend size .
if out = '' then out = 'C:\SPIRO.IMG'
if bigr = '' then do; bigr = 96; smallr = 60; pend = 54; end
if size = '' then size = 200
options results
address 'FPAINT.1'
'NEW' size size 16
if rc > 0 then do; say 'FPaint could not make a picture.'; exit 10; end
call palette
t0 = time('E')
n = spiro(bigr, smallr, pend, size)
say n 'pixels in' format(time('E') - t0,, 2) 's'
'SAVE' out
if rc = 0 then say 'Saved' out
exit 0

/* the colours: a blue ring of shades, black background */
palette:
'RGB 0 0 0 0'
do c = 1 to 15
    'RGB' c 255 - c * 12 64 + c * 12 255
end
'CLEAR 0'
return

/* plots the curve of ring R, wheel r, pen d in a size x size picture,
   a turn of the wheel in each colour; returns the pixels plotted */
spiro: procedure
parse arg bigr, smallr, pend, size
numeric digits 12
g = gcd(bigr, smallr)
turns = smallr % g                      /* turns round the ring until it closes */
steps = 360                             /* points per turn */
a = 2 * pi() / steps
k = (bigr - smallr) / smallr
parse value sincos(a) with sa ca
parse value sincos(k * a) with sb cb
ux = 1; uy = 0; vx = 1; vy = 0          /* (cos t, sin t), (cos kt, sin kt) */
scale = (size / 2 - 2) / (bigr - smallr + pend)
c = size / 2
n = 0
do turn = 1 to turns
    'PEN' 1 + (turn - 1) // 15
    do i = 1 to steps
        x = c + scale * ((bigr - smallr) * ux + pend * vx)
        y = c + scale * ((bigr - smallr) * uy - pend * vy)
        'PLOT' format(x,, 0) format(y,, 0)
        n = n + 1
        t = ux * ca - uy * sa; uy = ux * sa + uy * ca; ux = t
        t = vx * cb - vy * sb; vy = vx * sb + vy * cb; vx = t
    end
end
return n

gcd: procedure
parse arg a, b
do while b > 0; parse value b a // b with a b; end
return a

pi: return 3.14159265358979

/* "sine cosine" of x radians, by their series (ARexx has no SIN/COS) */
sincos: procedure
parse arg x
numeric digits 12
x = x // (2 * pi())
s = x; c = 1; ts = x; tc = 1
do i = 1 to 14
    ts = -ts * x * x / ((2 * i) * (2 * i + 1))
    tc = -tc * x * x / ((2 * i - 1) * (2 * i))
    s = s + ts; c = c + tc
end
return s c
