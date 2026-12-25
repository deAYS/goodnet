"""Draws Kilim Sans, kilim's default typeface: assets/fonts/KilimSans-{Regular,Bold}.ttf.

    pip install fonttools skia-pathops
    python scripts/build_font.py NotoSans-Bold.ttf

The argument is hinted/ttf/NotoSans-Bold.ttf of Noto Sans v2.015, the release
assets/fonts/NotoSans-Regular.ttf is from:
https://github.com/notofonts/latin-greek-cyrillic/releases/tag/NotoSans-v2.015

A humanist sans for user interfaces: open counters and apertures, curves a little
squarer than a circle, softened corners, figures of one width. Both weights come from
the same drawings, given a stem and a hairline. The Latin letters, figures and common
punctuation are drawn here and accented letters are composed from them; everything else
Noto Sans has (Greek, Cyrillic, symbols) is taken from it, so changing the default font
loses no character. Vertical metrics are Noto Sans's: a layout keeps its line heights.
"""
import math
import os
import sys
import unicodedata

import pathops
from fontTools import subset
from fontTools.misc.bezierTools import splitCubicAtT
from fontTools.otlLib.builder import PairPosBuilder
from fontTools.pens.boundsPen import BoundsPen
from fontTools.pens.cu2quPen import Cu2QuPen
from fontTools.pens.recordingPen import RecordingPen
from fontTools.pens.transformPen import TransformPen
from fontTools.pens.ttGlyphPen import TTGlyphPen
from fontTools.ttLib import TTFont
from fontTools.ttLib.tables.otBase import ValueRecord

FONTS = os.path.join(os.path.dirname(os.path.abspath(__file__)), "..", "assets", "fonts")
FAMILY = "Kilim Sans"
VERSION = "1.000"

XH, CAP, ASC, DESC = 536, 714, 766, -236
OV = 12       # overshoot of round shapes
K = 0.59      # how square a curve is: a circle is 0.552
FIG = 572     # every figure is as wide: numbers line up in a column


# --- shapes -------------------------------------------------------------------------

def poly(*pts):
    p = pathops.Path()
    pen = p.getPen()
    pen.moveTo(pts[0])
    for q in pts[1:]:
        pen.lineTo(q)
    pen.closePath()
    p.simplify(fix_winding=True)
    return p


def box(x0, y0, x1, y1):
    return poly((x0, y0), (x1, y0), (x1, y1), (x0, y1))


def add(*shapes):
    out = pathops.Path()
    for s in shapes:
        out = pathops.op(out, s, pathops.PathOp.UNION)
    return out


def sub(a, *cut):
    for c in cut:
        a = pathops.op(a, c, pathops.PathOp.DIFFERENCE)
    return a


def clip(a, x0=-999, y0=-999, x1=1999, y1=1999):
    return pathops.op(a, box(x0, y0, x1, y1), pathops.PathOp.INTERSECTION)


def move(p, dx=0, dy=0, sx=1, sy=1):
    out = pathops.Path()
    p.draw(TransformPen(out.getPen(), (sx, 0, 0, sy, dx, dy)))
    return out


def turn(p, w, h):
    """p turned half round inside a w x h box."""
    return move(p, w, h, -1, -1)


def flip(p, w):
    return move(p, w, 0, -1, 1)


def oval(x0, y0, x1, y1, k=K):
    cx, cy, a, b = (x0 + x1) / 2, (y0 + y1) / 2, (x1 - x0) / 2 * k, (y1 - y0) / 2 * k
    p = pathops.Path()
    pen = p.getPen()
    pen.moveTo((cx, y1))
    pen.curveTo((cx + a, y1), (x1, cy + b), (x1, cy))
    pen.curveTo((x1, cy - b), (cx + a, y0), (cx, y0))
    pen.curveTo((cx - a, y0), (x0, cy - b), (x0, cy))
    pen.curveTo((x0, cy + b), (cx - a, y1), (cx, y1))
    pen.closePath()
    return p


def ring(x0, y0, x1, y1, v, h):
    return sub(oval(x0, y0, x1, y1), oval(x0 + v, y0 + h, x1 - v, y1 - h))


def disc(cx, cy, r):
    return oval(cx - r, cy - r, cx + r, cy + r, 0.552)


def slant(x0, y0, x1, y1, w):
    """A straight diagonal, w wide measured along the x axis."""
    return poly((x0, y0), (x0 + w, y0), (x1 + w, y1), (x1, y1))


def limb(x0, y0, p0, x1, y1, p1, a0=0, a1=0):
    """A letter's straight diagonal from (x0, y0) up to (x1, y1), p0 and p1 thick at its
    ends, measured across it. a0, a1: where in its width the points are, 0 its left
    edge, 1 its right."""
    w0, w1 = p0, p1
    for _ in range(9):
        run = x1 + (.5 - a1) * w1 - x0 - (.5 - a0) * w0
        k = math.hypot(run, y1 - y0) / (y1 - y0)
        w0, w1 = p0 * k, p1 * k
    x0, x1 = x0 - a0 * w0, x1 - a1 * w1
    return poly((x0, y0), (x0 + w0, y0), (x1 + w1, y1), (x1, y1))


def cross(x0, x1, x2, x3, y, p, m):
    """x and X: from x0..x1 at the foot to x2..x3 at y, thinner (m) where they meet."""
    cx, cy = (x0 + x1) / 2, y * .515
    return add(limb(x0, 0, p, cx, cy, m, 0, .5), limb(x1, 0, p, cx, cy, m, 1, .5),
               limb(cx, cy, m, x2, y, p, .5, 0), limb(cx, cy, m, x3, y, p, .5, 1))


def bowl(xs, y0, x1, y1, v, h):
    """The right half of a ring, open at x = xs where bars run into it."""
    def half(x1, y0, y1):
        w = 2 * (x1 - xs)
        return clip(oval(x1 - w, y0, x1, y1), xs)
    return sub(half(x1, y0, y1), half(x1 - v, y0 + h, y1 - h))


def stroke(start, w, *segs, true=False):
    """A curve drawn with a width at each node, butt ends. A segment is
    (corner, end, width): a quarter turn; (None, end, width): a line; or
    (control, control, end, width). With true, both edges also keep the width halfway
    along a segment, which one that bends both ways needs."""
    left, right, p0, w0 = [], [], start, w

    def normal(a, b):
        dx, dy = b[0] - a[0], b[1] - a[1]
        n = math.hypot(dx, dy)
        return (-dy / n, dx / n)

    def mix(a, b, t):
        return (a[0] + (b[0] - a[0]) * t, a[1] + (b[1] - a[1]) * t)

    for seg in segs:
        if len(seg) == 4:
            c1, c2, p3, w1 = seg
        else:
            corner, p3, w1 = seg
            c1, c2 = (mix(p0, p3, 1 / 3), mix(p0, p3, 2 / 3)) if corner is None else (mix(p0, corner, K), mix(p3, corner, K))
        n0, n1 = normal(p0, c1), normal(c2, p3)
        for side, out in ((.5, left), (-.5, right)):
            a = (p0[0] + side * n0[0] * w0, p0[1] + side * n0[1] * w0)
            b = (p3[0] + side * n1[0] * w1, p3[1] + side * n1[1] * w1)
            k = l = math.dist(a, b) / math.dist(p0, p3)
            u, v = (c1[0] - p0[0], c1[1] - p0[1]), (c2[0] - p3[0], c2[1] - p3[1])
            turn = u[0] * v[1] - u[1] * v[0]
            if true and abs(turn) > .1 * math.hypot(*u) * math.hypot(*v):
                half = splitCubicAtT(p0, c1, c2, p3, .5)[0]
                n = normal(half[2], half[3])
                # The handles, k and l long, that take the edge through this point.
                x, y = ((half[3][d] + side * n[d] * (w0 + w1) / 2) * 8 / 3 - (a[d] + b[d]) * 4 / 3 for d in (0, 1))
                k, l = (max(z, .1) for z in ((x * v[1] - y * v[0]) / turn, (u[0] * y - u[1] * x) / turn))
            out.append((a, (a[0] + u[0] * k, a[1] + u[1] * k), (b[0] + v[0] * l, b[1] + v[1] * l), b))
        p0, w0 = p3, w1
    p = pathops.Path()
    pen = p.getPen()
    pen.moveTo(left[0][0])
    for a, q1, q2, b in left:
        pen.lineTo(a)
        pen.curveTo(q1, q2, b)
    for a, q1, q2, b in reversed(right):
        pen.lineTo(b)
        pen.curveTo(q2, q1, a)
    pen.closePath()
    p.simplify(fix_winding=True)
    return p


def tidy(segs, r):
    """Takes out what a cut left of an edge, too short to round the corners at its ends:
    the edges beside it are taken on to where they meet."""
    i = 0
    while i < len(segs) and len(segs) > 3:
        a, s, b = segs[i - 1], segs[i], segs[(i + 1) % len(segs)]
        if math.dist(s[0], s[3]) >= r:
            i += 1
            continue
        p, q = a[3], b[0]
        u = next((p[0] - c[0], p[1] - c[1]) for c in (a[2], a[1], a[0]) if math.dist(c, p) > .1)
        v = next((c[0] - q[0], c[1] - q[1]) for c in (b[1], b[2], b[3]) if math.dist(c, q) > .1)
        turn = u[0] * v[1] - u[1] * v[0]
        meet = ((p[0] + q[0]) / 2, (p[1] + q[1]) / 2)
        if abs(turn) > .3 * math.hypot(*u) * math.hypot(*v):
            k = ((q[0] - p[0]) * v[1] - (q[1] - p[1]) * v[0]) / turn
            on = (p[0] + u[0] * k, p[1] + u[1] * k)
            meet = on if math.dist(on, meet) < 2 * r else meet
        segs[i - 1] = (a[0], a[1], (a[2][0] + meet[0] - p[0], a[2][1] + meet[1] - p[1]), meet, a[4])
        segs[(i + 1) % len(segs)] = (meet, (b[1][0] + meet[0] - q[0], b[1][1] + meet[1] - q[1]), b[2], b[3], b[4])
        del segs[i]
    return segs


def soften(shape, r):
    """Rounds the outer corners of a shape by about r; inner ones stay sharp."""
    rec = RecordingPen()
    shape.draw(rec)
    out = pathops.Path()
    pen = out.getPen()
    contour, at = [], None

    def close():
        segs = tidy([s for s in contour if math.dist(s[0], s[3]) > .5], r * 1.1)
        if len(segs) < 2:
            return
        n, cuts = len(segs), []
        for i in range(n):
            a, b = segs[i - 1], segs[i]
            u = next(((a[3][0] - q[0], a[3][1] - q[1]) for q in (a[2], a[1], a[0]) if math.dist(q, a[3]) > .1))
            v = next(((q[0] - b[0][0], q[1] - b[0][1]) for q in (b[1], b[2], b[3]) if math.dist(q, b[0]) > .1))
            angle = math.atan2(u[0] * v[1] - u[1] * v[0], u[0] * v[0] + u[1] * v[1])
            # Contours run counter-clockwise: a left turn is an outer corner.
            room = min(math.dist(a[0], a[3]), math.dist(b[0], b[3])) * .4
            cuts.append(min(r * min(1.6, abs(math.tan(angle / 2))) if angle < 2.6 else r, room) if angle > .35 else 0)
        done = []
        for i in range(n):
            s, c0, c1 = segs[i][:4], cuts[i], cuts[(i + 1) % n]
            size = max(math.dist(s[0], s[3]), 1)
            if c1:
                s = splitCubicAtT(*s, 1 - c1 / size)[0]
            if c0:
                s = splitCubicAtT(*s, c0 / (size - c1))[-1]
            done.append(s)
        pen.moveTo(done[0][0])
        for i in range(n):
            s, nxt = done[i], done[(i + 1) % n]
            if segs[i][4]:
                pen.lineTo(s[3])
            else:
                pen.curveTo(s[1], s[2], s[3])
            if cuts[(i + 1) % n]:
                corner = segs[i][3]
                pen.curveTo(tuple(s[3][k] + (corner[k] - s[3][k]) * .58 for k in (0, 1)),
                            tuple(nxt[0][k] + (corner[k] - nxt[0][k]) * .58 for k in (0, 1)), nxt[0])
        pen.closePath()

    for op, args in rec.value:
        if op == "moveTo":
            contour, at, first = [], args[0], args[0]
        elif op == "lineTo":
            q = args[0]
            contour.append((at, (at[0] + (q[0] - at[0]) / 3, at[1] + (q[1] - at[1]) / 3),
                            (at[0] + (q[0] - at[0]) * 2 / 3, at[1] + (q[1] - at[1]) * 2 / 3), q, True))
            at = q
        elif op in ("curveTo", "qCurveTo"):
            if op == "qCurveTo":
                assert len(args) == 2, args
                c, q = args
                args = tuple((e[0] + (c[0] - e[0]) * 2 / 3, e[1] + (c[1] - e[1]) * 2 / 3) for e in (at, q)) + (q,)
            contour.append((at, *args, False))
            at = args[2]
        else:
            if math.dist(at, first) > .5:
                q = first
                contour.append((at, (at[0] + (q[0] - at[0]) / 3, at[1] + (q[1] - at[1]) / 3),
                                (at[0] + (q[0] - at[0]) * 2 / 3, at[1] + (q[1] - at[1]) * 2 / 3), q, True))
            close()
    return out


# --- the drawings ---------------------------------------------------------------------

class Drawing:
    """One weight. s, t: a lowercase stem and its horizontals; c, h: a capital's."""

    def __init__(self, s, t, c, h, soft, dot):
        self.s, self.t, self.c, self.h, self.soft, self.dot = s, t, c, h, soft, dot
        self.g = s - 88               # how much heavier than Regular
        self.G = {}                   # name -> (shape, advance)
        self.lowercase()
        self.capitals()
        self.figures()
        self.marks()
        self.punctuation()
        self.special()

    # A diagonal's weight in stems, and what Bold takes off it per unit: at its free end,
    # an inner stroke of w, where two meet.
    DIAGONAL = (.98, .0002), (.9, .0012), (.8, .0014)

    # Lowercase.

    def shoulder(self, x0, x1, top=XH + OV):
        """From the stem at x0 over to a stem at x1, whose upper part it is."""
        s, t = self.s, self.t
        a = x0 + s + (x1 - x0 - s) * .56
        y = top - 206
        return add(stroke((x0 + s * .62, top - 190), t * .5,
                          ((x0 + s * .66, top - 100), (a - (a - x0 - s * .6) * .5, top - t / 2), (a, top - t / 2), t),
                          ((x1 + s / 2, top - t / 2), (x1 + s / 2, y), s)),
                   box(x1, 0, x1 + s, y + 1))

    def ess(self, x0, x1, top, v, h):
        """s and S: v is the spine's weight, h the ends'."""
        ht, hb, w = top - h / 2, -OV + h / 2, x1 - x0
        a, b = x0 + v / 2, x1 - v / 2
        ya, yb = top * .742, top * .262          # where the two bowls are widest
        mx, my = (a + b) / 2, (ya + yb) / 2
        dx, dy = w * .23, (ya - yb) * .17        # the spine's slope at its middle
        p = stroke((x1 + w * .02, ht - top * .09), h, ((x1 - w * .13, ht - top * .026), (x1 - w * .3, ht), (x1 - w * .46, ht), h),
                   ((a, ht), (a, ya), v), ((a, ya - (ya - yb) * .24), (mx - dx, my + dy), (mx, my), v * 1.04),
                   ((mx + dx, my - dy), (b, yb + (ya - yb) * .24), (b, yb), v), ((b, hb), (x0 + w * .46, hb), h),
                   ((x0 + w * .3, hb), (x0 + w * .12, hb + top * .03), (x0 - w * .04, hb + top * .098), h),
                   true=True)
        return sub(p, box(x1 - w * .05, my, 1999, 999), box(-999, -99, x0 - w * .005, my))

    @staticmethod
    def kay(x, arm, leg, low, high, p, j, at):
        """The arm and leg of k and K, right of a stem that ends at x: the leg grows out of the arm."""
        k = (arm - x) / (high - low)
        up = x + k * (at - low) - j * math.hypot(k, 1) / 2       # the arm's middle there
        return add(limb(x, low, j, arm, high, p * .96, 1, 1), limb(leg, 0, p, up, at, j, 1, .5))

    @staticmethod
    def vee(x, foot, p, j, y):
        """The left leg of v and V, from x at the top to the middle of a foot at x = 0."""
        return limb(-foot / 2, 0, j, x, y, p)

    @staticmethod
    def double(w, x, foot, p, i, j, y):
        """w and W: i is the inner strokes' weight, j everyone's where they meet."""
        q = (x + p * .53 + w / 2) / 2
        half = add(limb(q - foot / 2, 0, j, x, y, p), limb(q + foot / 2, 0, j, w / 2, y, i, 1, .5))
        return add(half, flip(half, w))

    def lowercase(self):
        G, s, t, g = self.G, self.s, self.t, self.g
        # A diagonal looks as heavy as a stem when it is a little thinner, and thinner still
        # where two of them meet.
        p, i, j = (s * (k - g * b) for k, b in self.DIAGONAL)
        x = 82 - g * .22              # where a left stem starts
        top, bot = XH + OV, -OV       # of round letters
        ht, hb = top - t / 2, bot + t / 2

        n2 = x + s + 268 - g * .2
        nw = n2 + s + x - 6
        G["n"] = add(box(x, 0, x + s, XH), self.shoulder(x, n2)), nw
        G["h"] = add(box(x, 0, x + s, ASC), self.shoulder(x, n2)), nw
        G["u"] = turn(G["n"][0], nw, XH), nw
        mw = 246 - g * .28
        m2 = x + s + mw
        m3 = m2 + s + mw
        G["m"] = add(box(x, 0, x + s, XH), self.shoulder(x, m2), self.shoulder(m2, m3)), m3 + s + x - 6
        rx = x + s + 196 + g * .1
        G["r"] = add(box(x, 0, x + s, XH),
                     clip(stroke((x + s * .62, top - 196), t * .52,
                                 ((x + s * .7, top - 100), (x + s + 34, ht), (x + s + 122, ht), t),
                                 ((x + s + 160, ht), (rx - 10, ht - 3), (rx + 30, ht - 12), t * 1.05)), x1=rx)), rx + 18

        # The bowl of b d p q g: thinner where it meets the stem.
        bx = 48 - g * .15
        dx = bx + s + 284 - g * .24
        dw = dx + s + x
        lobe = clip(sub(oval(bx, bot, dx + s * .56, top), oval(bx + s, bot + t, dx + 6, top - t)), x1=dx + s * .5)
        G["d"] = add(lobe, box(dx, 0, dx + s, ASC)), dw
        G["q"] = add(lobe, box(dx, DESC, dx + s, XH)), dw
        G["b"] = turn(add(lobe, box(dx, XH - ASC, dx + s, XH)), dw, XH), dw
        G["p"] = turn(add(lobe, box(dx, 0, dx + s, XH - DESC)), dw, XH), dw
        gb = DESC - 4 + t / 2
        G["g"] = add(lobe, box(dx, 10, dx + s, XH),
                     clip(stroke((dx + s / 2, 12), s, ((dx + s / 2, gb), (274, gb), t),
                                 ((206, gb), (150, gb + 12), (76, gb + 40), t)), x0=100 - g * .1)), dw

        ow = 510 + g * .5
        G["o"] = ring(bx, bot, bx + ow, top, s + 2, t), 2 * bx + ow
        cx, cr = bx + 254 + g * .1, bx + 414 + g * .35
        G["c"] = clip(stroke((cr + 30, ht - 42), t, ((cr - 36, ht - 12), (cx + 74, ht), (cx, ht), t),
                             ((bx + s / 2, ht), (bx + s / 2, XH / 2), s + 2), ((bx + s / 2, hb), (cx, hb), t),
                             ((cx + 74, hb), (cr - 36, hb + 12), (cr + 30, hb + 42), t)), x1=cr), cr + 34 - g * .1
        ew = 484 + g * .5
        er, bar = bx + ew, 236 - g * .06
        G["e"] = add(clip(stroke((er - s * .48, bar), s * .97, ((er - s * .48, bar + 10), (er - s * .48, bar + 24), (er - s * .48, bar + 34), s * .97),
                                 ((er - s * .48, ht), (bx + ew * .51, ht), t), ((bx + s / 2, ht), (bx + s / 2, XH / 2), s + 2),
                                 ((bx + s / 2, hb), (bx + ew * .54, hb), t),
                                 ((bx + ew * .54 + 80, hb), (er - 80, hb + 14), (er - 8, hb + 46), t)), x1=er),
                     box(bx + s * .5, bar, er - s * .5, bar + t * .9)), er + bx - 4
        G["e"] = sub(G["e"][0], box(er - 34, -99, er + 99, bar - 60)), G["e"][1]

        ax = 340 + g * .16
        am = 318 - t * .45            # the middle of the bowl's roof
        G["a"] = add(clip(stroke((58, ht - 54), t, ((130, ht - 16), (176, ht), (232, ht), t),
                                 ((ax + s / 2, ht), (ax + s / 2, XH - 172), s)), x0=88 - g * .16),
                     stroke((ax + s * .5, am), t * .88, (None, (236 + g * .1, am), t * .9),
                            ((bx - 2 + s / 2, am), (bx - 2 + s / 2, 150), s * .98), ((bx - 2 + s / 2, hb), (206 + g * .12, hb), t),
                            ((286 + g * .1, hb), (ax + s * .3, 56), (ax + s * .4, 150), t * .55))), ax + s + x - 4
        self.ae = add(G["a"][0], box(ax, 72 + g * .3, ax + s, XH - 170))      # no foot: e closes it below
        G["a"] = add(G["a"][0], box(ax, 0, ax + s, XH - 170)), G["a"][1]

        fx = 96 - g * .1
        fa = ASC + 8 - t / 2
        G["f"] = add(box(fx, 0, fx + s, 581),
                     clip(stroke((fx + s / 2, 580), s, ((fx + s / 2, fa), (fx + s / 2 + 136, fa), t),
                                 ((fx + s / 2 + 172, fa), (fx + s + 150, fa - 4), (fx + s + 190, fa - 14), t)), x1=fx + s + 168),
                     box(24, XH - t, fx + s + 146, XH)), fx + s + 160 - g * .1
        G["t"] = add(box(fx, 150, fx + s, 684), box(24, XH - t, fx + s + 156, XH),
                     clip(stroke((fx + s / 2, 151), s, ((fx + s / 2, hb), (fx + s / 2 + 124, hb), t),
                                 ((fx + s / 2 + 160, hb), (fx + s + 130, hb + 6), (fx + s + 180, hb + 20), t)), x1=fx + s + 156)), fx + s + 186
        G["dotlessi"] = box(x, 0, x + s, XH), 2 * x + s
        G["i"] = add(G["dotlessi"][0], disc(x + s / 2, 700, self.dot)), 2 * x + s
        hook = add(box(x, 0, x + s, XH), clip(stroke((x + s / 2, 1), s, ((x + s / 2, gb), (x + s / 2 - 140, gb), t),
                                                     ((x - 124, gb), (x - 144, gb + 2), (x - 170, gb + 8), t)), x0=x - 124))
        G["dotlessj"] = hook, 2 * x + s
        G["j"] = add(hook, disc(x + s / 2, 700, self.dot)), 2 * x + s
        # l ends in a small tail, so that Il1 are three different shapes.
        G["l"] = add(box(x, 130, x + s, ASC),
                     clip(stroke((x + s / 2, 131), s, ((x + s / 2, hb + 6), (x + s / 2 + 98, hb + 6), t),
                                 ((x + s + 70, hb + 6), (x + s + 84, hb + 7), (x + s + 110, hb + 12), t)), x1=x + s + 88)), x + s + 112
        kx = x + s + 312 + g * .3
        G["k"] = add(box(x, 0, x + s, ASC), clip(self.kay(x + s, kx - 8, kx + 8, 166 - g * .2, XH, p, j, 316), x0=x + 1)), kx + 14

        sr = 440 + g * .34
        G["s"] = self.ess(56 - g * .1, sr, top, s * .98, t), sr + 40 - g * .1

        vw = 528 + g * .5
        leg = self.vee(14 - vw / 2, s * 1.02, p, j, XH)
        G["v"] = move(add(leg, flip(leg, 0)), vw / 2), vw
        ww = 800 + g * .8
        G["w"] = self.double(ww, 15, s * .98, p, i, j, XH), ww
        xw = 520 + g * .5
        G["x"] = cross(16, xw - 16, 22, xw - 22, XH, p, s * .84), xw
        yb = DESC - 2 + t / 2
        r0 = (vw - 14 - p * .54, XH)
        r1 = (vw / 2 - 30, -74)
        run = (r0[0] - r1[0]) / (r0[1] - r1[1])
        G["y"] = add(limb(r1[0] - r1[1] * run - p * .52, 0, j, 14, XH, p),
                     clip(stroke((r0[0] + run * 60, r0[1] + 60), p, (None, r1, p * .97),
                                 ((r1[0] - 46, r1[1] - 120), (r1[0] - 92, yb), (r1[0] - 176, yb), t),
                                 ((r1[0] - 196, yb), (r1[0] - 210, yb + 2), (r1[0] - 240, yb + 8), t)), x0=34, y1=XH)), vw
        zw = 474 + g * .4
        G["z"] = add(box(48, XH - t, zw - 42, XH), box(38, 0, zw - 36, t), limb(38, t - 1, i * 1.04, zw - 42, XH - t + 1, i * 1.04, 0, 1)), zw

    # Capitals.

    def capitals(self):
        G, c, h, g = self.G, self.c, self.h, self.g
        x = 92 - g * .26
        top, bot = CAP + OV, -OV
        ht, hb, mid = top - h / 2, bot + h / 2, CAP / 2

        def stem(at=x, w=c):
            return box(at, 0, at + w, CAP)

        def bar(y, x1, x0=x):         # y: its lower edge
            return box(x0, y, x1, y + h)

        p, i, j = (c * (k - g * b) for k, b in self.DIAGONAL)
        aw = 652 + g * .55
        side = limb(12, 0, p, aw / 2 - c * .52, CAP, j)
        G["A"] = add(side, flip(side, aw), box(aw * .22, 186 - g * .1, aw * .78, 186 - g * .1 + h * .94)), aw
        vw = 626 + g * .55
        leg = self.vee(10 - vw / 2, c * 1.02, p, j, CAP)
        G["V"] = move(add(leg, flip(leg, 0)), vw / 2), vw
        ww = 936 + g * .9
        G["W"] = self.double(ww, 13, c * .98, p, i, j, CAP), ww

        b1, b2, bm = 512 + g * .5, 552 + g * .55, 350 - g * .02
        G["B"] = add(stem(), bar(CAP - h, 312), bar(0, 332), bar(bm, 322), bowl(306, bm, b1, CAP, c * .98, h),
                     bowl(326, 0, b2, bm + h, c, h)), b2 + 50 - g * .1
        cl = 54 - g * .12
        cr, cx = 580 + g * .3, 368 + g * .1

        def open_c(r):
            return stroke((r + 26, ht - 62), h, ((r - 60, ht - 14), (cx + 92, ht), (cx, ht), h),
                          ((cl + c / 2, ht), (cl + c / 2, mid), c + 4), ((cl + c / 2, hb), (cx, hb), h),
                          ((cx + 92, hb), (r - 60, hb + 14), (r + 26, hb + 62), h))
        G["C"] = clip(open_c(cr), x1=cr), cr + 40 - g * .1
        dw = 656 + g * .45
        G["D"] = add(stem(), bar(CAP - h, 312), bar(0, 312), bowl(300, 0, dw, CAP, c + 4, h)), dw + 54 - g * .12
        ew = 502 + g * .35
        G["E"] = add(stem(), bar(CAP - h, ew), bar(0, ew + 6), bar(mid - h * .44, ew - 32)), ew + 48 - g * .1
        G["F"] = add(stem(), bar(CAP - h, ew), bar(mid - h * .62, ew - 34)), ew + 24 - g * .1
        gr = 636 + g * .4
        G["G"] = add(sub(clip(open_c(gr - 40), x1=gr), box(cx + 40, -99, gr + 90, mid + 22), box(gr - 46, mid, gr + 90, 999)),
                     box(gr - c, 92, gr, mid + 16), box(cx + 16, mid + 16 - h, gr, mid + 16),
                     clip(stroke((cx, hb), h, ((cx + 110, hb), (gr - 84, hb + 14), (gr + 24, hb + 70), h)), x1=gr)), gr + 74 - g * .2
        hx = x + c + 370 - g * .1
        G["H"] = add(stem(), stem(hx), bar(mid - h * .44, hx + 5)), hx + c + x
        G["I"] = stem(), 2 * x + c
        jx = 218 + g * .1
        G["J"] = add(box(jx, 190, jx + c, CAP),
                     clip(stroke((jx + c / 2, 191), c, ((jx + c / 2, hb), (jx + c / 2 - 148, hb), h),
                                 ((jx - 140, hb), (40, hb + 10), (0, hb + 26), h)), x0=22)), jx + c + x - 6
        kx = 606 + g * .55
        G["K"] = add(stem(), clip(self.kay(x + c, kx - 26, kx + 6, 228 - g * .2, CAP, p, j, 424), x0=x + 1)), kx + 10
        G["L"] = add(stem(), bar(0, 478 + g * .3)), 494 + g * .25
        mx = x + 622 + g * .5
        mm = (x + mx + c) / 2
        cc = c - g * .27              # M and N hold three strokes: Bold's stems give way
        G["M"] = add(stem(w=cc), stem(mx + c - cc, cc), limb(mm - c * .5, 0, j, x, CAP, i), limb(mm + c * .5, 0, j, mx + c, CAP, i, 1, 1)), mx + c + x
        nx = x + c + 394 - g * .1
        G["N"] = add(stem(w=cc), stem(nx + c - cc, cc), limb(nx + c, 0, i * 1.03, x, CAP, i * 1.03, 1, 0)), nx + c + x
        ow = 668 + g * .5
        G["O"] = ring(cl, bot, cl + ow, top, c + 4, h), 2 * cl + ow
        qx = cl + ow
        qm = cl + ow / 2              # the tail grows out of the bowl
        G["Q"] = add(G["O"][0], stroke((qm - 30, hb), h * .6, ((qm + 70, hb), (qm + 110, -128), (qx - 34, -122), c * .84))), G["O"][1]
        pr, pm = 530 + g * .5, 282 - g * .1
        def loop(y):
            return add(stem(), bar(CAP - h, 312), bar(y, 312), bowl(296, y, pr, CAP, c, h))
        G["P"] = loop(pm), pr + 44 - g * .1
        G["R"] = add(loop(pm + 12), limb(pr + 30, 0, p, 262 + g * .1, pm + 40, j, 1, 0)), pr + 48 - g * .05
        sr = 530 + g * .38
        G["S"] = self.ess(60 - g * .1, sr, top, c, h), sr + 46 - g * .1
        tw = 588 + g * .4
        G["T"] = add(box(20, CAP - h, tw - 20, CAP), box(tw / 2 - c / 2, 0, tw / 2 + c / 2, CAP)), tw
        ux = x + c + 360 - g * .1
        um = (x + ux + c) / 2
        G["U"] = add(box(x - 4, 250, x - 4 + c, CAP), box(ux + 4, 250, ux + 4 + c, CAP),
                     stroke((x - 4 + c / 2, 251), c, ((x - 4 + c / 2, hb), (um, hb), h), ((ux + 4 + c / 2, hb), (ux + 4 + c / 2, 251), c))), ux + c + x
        xw = 606 + g * .5
        G["X"] = cross(14, xw - 14, 24, xw - 24, CAP, p, c * .84), xw
        yw = 590 + g * .5
        arm = clip(limb(yw / 2 - c / 2, 270, j, 10, CAP, p), x1=yw / 2 + c / 2)
        G["Y"] = add(box(yw / 2 - c / 2, 0, yw / 2 + c / 2, 300), arm, flip(arm, yw)), yw
        zw = 588 + g * .4
        G["Z"] = add(box(50, CAP - h, zw - 50, CAP), box(40, 0, zw - 40, h), limb(40, h - 1, i * 1.04, zw - 50, CAP - h + 1, i * 1.04, 0, 1)), zw

    def figures(self):
        G, s, t, g = self.G, self.s, self.t, self.g
        h = CAP
        top, bot = h + OV, -OV
        ht, hb = top - t / 2, bot + t / 2
        e = g * .16                   # a figure keeps its width; bold eats the margins
        G["zero"] = ring(52 - e, bot, 520 + e, top, s + 4, t), FIG
        one = 262 - g * .4
        G["one"] = add(box(one, 0, one + s + 2, h), poly((one + 4, h), (one + 4, h - 96 - g * .7), (106 - e, h - 176 - g * .7), (106 - e, h - 88))), FIG
        # The diagonal's left edge comes down on the bar's left end, as in Z.
        foot = 62 - e + s * .94 / 2 * 1.34
        G["two"] = add(clip(stroke((40, ht - 86), t, ((112, ht - 26), (178, ht), (252, ht), t),
                                   ((472 + e - s / 2, ht), (472 + e - s / 2, 520), s + 2),
                                   ((472 + e - s / 2, 396), (foot + 214, t + 243), (foot - 44, t - 50), s * .94)), x0=62 - e, y0=2),
                       box(62 - e, 0, 506 + e, t)), FIG
        m = 372
        G["three"] = add(clip(stroke((30, ht - 58), t, ((110, ht - 18), (170, ht), (240, ht), t),
                                     ((464 + e - s / 2, ht), (464 + e - s / 2, 548 - g * .02), s), ((464 + e - s / 2, m), (260, m), t * .92),
                                     (None, (190, m), t * .92)), x0=74 - e),
                         clip(stroke((190, m), t * .92, (None, (256, m), t * .92), ((490 + e - s / 2, m), (490 + e - s / 2, 194), s + 4),
                                     ((490 + e - s / 2, hb), (238, hb), t), ((166, hb), (110, hb + 12), (24, hb + 46), t)), x0=56 - e)), FIG
        G["four"] = add(box(340 - g * .3, 0, 340 - g * .3 + s, h), box(26 - e, 160 - g * .1, 546 + e, 160 - g * .1 + t),
                        limb(26 - e, 160 - g * .1 + t - 1, s * (.88 - g * .0016), 340 - g * .3 + s, h, s * (.88 - g * .0016), 0, 1)), FIG
        G["five"] = add(box(112 - e, h - t, 470 + e, h), box(112 - e, 400, 112 - e + s * .92, h),
                        clip(stroke((64 - e, 372), t, ((130, 412), (200, 436), (262, 436), t),
                                    ((500 + e - s / 2, 436), (500 + e - s / 2, 216), s + 4), ((500 + e - s / 2, hb), (240, hb), t),
                                    ((166, hb), (118, hb + 12), (30, hb + 44), t)), x0=62 - e)), FIG
        G["five"] = sub(G["five"][0], box(-99, 300, 112 - e, 500)), FIG
        six = add(ring(54 - e, bot, 522 + e, 446 + g * .05, s + 2, t),
                  clip(stroke((54 - e + s / 2 + 1, 216), s + 2, ((54 - e + s / 2 + 1, 522), (172, ht), (354, ht), t),
                              ((398, ht), (436, ht - 5), (500, ht - 20), t)), x1=462 + e))
        G["six"] = six, FIG
        G["nine"] = turn(six, FIG, h), FIG
        G["seven"] = add(box(50 - e, h - t, 520 + e, h), limb(150 - g * .3, 0, s * .97, 520 + e, h - t + 1, s * .9, 0, 1)), FIG
        G["eight"] = add(ring(78 - e, 346 - g * .02, 494 + e, top, s, t * .97), ring(52 - e, bot, 520 + e, 346 - g * .02 + t * .97, s + 4, t)), FIG

    # Marks are drawn around x = 0 for a lowercase letter: above ones over XH, below ones under 0.
    def marks(self):
        g = self.g
        m = 58 + g * .5               # a mark's stroke
        up, tall = CAP - 92, 146      # where a mark above starts, how tall it is
        r = self.dot
        dia = poly((-140 - g * .1, up), (-140 - g * .1 + m * 1.3, up), (0, up + tall - m * .95), (140 + g * .1 - m * 1.3, up),
                   (140 + g * .1, up), (m * .62, up + tall), (-m * .62, up + tall))
        hy = up + tall - m / 2
        self.M = {
            "gravecomb": poly((-118 - g * .2, up + tall), (-118 - g * .2 + m * 1.7, up + tall), (62 + g * .1, up), (62 + g * .1 - m * 1.12, up)),
            "circumflex": dia,
            "caron": move(dia, 0, 2 * up + tall, 1, -1),
            "tilde": stroke((-146, up + 20), m, ((-126, up + 92), (-70, up + 104), (0, up + 62), m), ((70, up + 20), (126, up + 32), (146, up + 104), m)),
            "macron": box(-134, up + 34, 134, up + 34 + m),
            "breve": stroke((-122 - g * .1, up + tall), m, ((-122 - g * .1, up + m * .42), (0, up + m * .42), m), ((122 + g * .1, up + m * .42), (122 + g * .1, up + tall), m)),
            "dotabove": disc(0, 700, r),
            "dieresis": add(disc(-100 - g * .14, 700, r * .95), disc(100 + g * .14, 700, r * .95)),
            "ring": ring(-94 - g * .1, up - 20, 94 + g * .1, up + 168 + g * .1, m * .9, m * .86),
            "hook": stroke((-54, hy - 16), m, ((-26, hy + 2), (-8, hy + 6), (14, hy + 6), m), ((62, hy + 6), (62, hy - 36), m),
                           ((62, hy - 76), (4, hy - 66), (4, up - 12), m)),
            "dotbelow": disc(0, -124, r * .95),
            # One arc that leaves the letter and hooks back, without a corner.
            "cedilla": stroke((-30, 20), m * .8, ((6, -24), (62, -56), (62, -112), m), ((62, -164), (14, -188), (-22, -188), m * .92),
                              ((-44, -188), (-62, -186), (-84, -180), m * .84), true=True),
            "commabelow": poly((-m * .5, -70), (m * .95, -70), (m * .1, -226), (-m * .95, -226)),
            "ogonek": stroke((56, 14), m * .8, ((0, -34), (-32, -78), (-32, -128), m), ((-32, -198), (46, -198), m * .9), ((66, -198), (84, -194), (104, -186), m * .9)),
            "macronbelow": box(-134, -150, 134, -150 + m),
            "horn": stroke((-44, -44), m * .9, ((36, -40), (62, -6), (58, 66), m * 1.05)),
        }
        self.M["acutecomb"] = move(self.M["gravecomb"], 0, 0, -1, 1)
        self.M["dblacute"] = add(move(self.M["acutecomb"], -84 - g * .2, 0, .86, 1), move(self.M["acutecomb"], 92 + g * .2, 0, .86, 1))

    def punctuation(self):
        G, s, t, g = self.G, self.s, self.t, self.g
        r = self.dot + 2
        a = 122 + g * .3              # where a dot stands
        dot = disc(0, r - 4, r)
        comma = add(clip(dot, y0=r - 30), poly((-r * .2, r - 4), (r, r - 4), (r * .92, r - 40), (-r * .1, -124), (-r * 1.15, -124), (-r * .5, 0)))
        G["period"] = move(dot, a), 2 * a
        G["comma"] = move(comma, a), 2 * a
        G["colon"] = add(move(dot, a), move(dot, a, XH - 2 * r)), 2 * a
        G["semicolon"] = add(move(comma, a), move(dot, a, XH - 2 * r)), 2 * a
        G["ellipsis"] = add(*(move(dot, a + 250 * k + g * .2 * k) for k in range(3))), 2 * a + 500 + g * .4
        G["periodcentered"] = move(dot, a, 262), 2 * a
        G["bullet"] = disc(190, 338, 108), 380
        w = s * .56
        ex = poly((a - w, CAP), (a + w, CAP), (a + w * .74, 216), (a - w * .74, 216))
        G["exclam"] = add(ex, move(dot, a)), 2 * a
        G["exclamdown"] = turn(G["exclam"][0], 2 * a, XH), 2 * a
        ht = CAP + OV - t / 2
        q = add(clip(stroke((16, ht - 62), t, ((90, ht - 20), (146, ht), (204, ht), t), ((392 + g * .3 - s / 2, ht), (392 + g * .3 - s / 2, 552), s),
                            ((392 + g * .3 - s / 2, 420), (218, 400), (218, 262), s * .94), (None, (218, 216), s * .94)), x0=42), move(dot, 218))
        G["question"] = q, 440 + g * .3
        G["questiondown"] = turn(q, 440 + g * .3, XH), 440 + g * .3
        tick = poly((-w * .95, CAP), (w * .95, CAP), (w * .66, 462), (-w * .66, 462))
        G["quotesingle"] = move(tick, 112), 224
        G["quotedbl"] = add(move(tick, 112), move(tick, 262 + g * .5)), 374 + g * .5
        hi = CAP - 2 * r + 6
        lq = turn(comma, 0, 0)
        lo = CAP - 124
        G["quoteright"] = move(comma, a, hi), 2 * a
        G["quoteleft"] = move(lq, a, lo), 2 * a
        gap = 186 + g * .5
        G["quotedblright"] = add(move(comma, a, hi), move(comma, a + gap, hi)), 2 * a + gap
        G["quotedblleft"] = add(move(lq, a, lo), move(lq, a + gap, lo)), 2 * a + gap
        G["quotesinglbase"] = G["comma"]
        G["quotedblbase"] = add(move(comma, a), move(comma, a + gap)), 2 * a + gap
        y = 232 - g * .1
        G["hyphen"] = box(44, y, 286, y + t), 330
        G["endash"] = box(44, y, 484, y + t * .94), 528
        G["emdash"] = box(44, y, 884, y + t * .94), 928
        G["underscore"] = box(0, -132, 460, -132 + t * .8), 460
        d = s * .98
        G["slash"] = slant(16, -70, 290, CAP + 40, d), 306 + d
        G["backslash"] = flip(G["slash"][0], 306 + d), 306 + d
        G["bar"] = box(170 - d * .42, DESC, 170 + d * .42, ASC), 340
        par = stroke((296, 792), s * .8, ((168, 650), (72 + s * .46, 480), (72 + s * .46, 280), s * .96),
                     ((72 + s * .46, 80), (168, -90), (296, -232), s * .8))
        par = clip(par, y0=-206, y1=766)
        G["parenleft"] = par, 338
        G["parenright"] = flip(par, 338), 338
        brk = add(box(96, -206, 96 + s * .9, ASC), box(96, ASC - t * .9, 296 + g * .2, ASC), box(96, -206, 296 + g * .2, -206 + t * .9))
        G["bracketleft"] = brk, 334
        G["bracketright"] = flip(brk, 334), 334
        bx = 168
        brc = stroke((332, ASC - t * .43), t * .86, ((bx, ASC - t * .43), (bx, 630), s * .86), (None, (bx, 420), s * .86),
                     ((bx, 280), (34, 280), t * .7))
        brc = add(brc, move(brc, 0, 560, 1, -1))
        G["braceleft"] = brc, 366
        G["braceright"] = flip(brc, 366), 366
        o = t * .5                    # math strokes
        p = 359
        G["plus"] = add(box(50, p - o, 522, p + o), box(286 - o, p - 236, 286 + o, p + 236)), FIG
        G["minus"] = box(50, p - o, 522, p + o), FIG
        gp = 100 + g * .2
        G["equal"] = add(box(50, p + gp - o, 522, p + gp + o), box(50, p - gp - o, 522, p - gp + o)), FIG
        lt = poly((518, 110), (518, 110 + t * 1.12), (168 + g * .5, p), (518, 608 - t * 1.12), (518, 608), (54, p + t * .55), (54, p - t * .55))
        G["less"] = lt, FIG
        G["greater"] = flip(lt, FIG), FIG
        k = t * .72
        G["multiply"] = add(poly((92, 165 + k), (92 + k, 165), (480, 553 - k), (480 - k, 553)), poly((92, 553 - k), (92 + k, 553), (480, 165 + k), (480 - k, 165))), FIG
        G["divide"] = add(G["minus"][0], disc(286, p + 168, r * .96), disc(286, p - 168, r * .96)), FIG
        G["asciitilde"] = stroke((56, 300), t, ((92, 380), (180, 420), (286, 359), t), ((392, 298), (480, 338), (516, 418), t)), FIG
        G["asciicircum"] = add(slant(52, 330, 286 - s * .56, CAP, s * 1.0), flip(slant(52, 330, 286 - s * .56, CAP, s * 1.0), FIG)), FIG
        arm = poly((-o * .84, 0), (o * .84, 0), (o * 1.06, 206), (-o * 1.06, 206))
        arms = []
        for n in range(5):
            ang = math.radians(72 * n)
            piece = pathops.Path()
            arm.draw(TransformPen(piece.getPen(), (math.cos(ang), math.sin(ang), -math.sin(ang), math.cos(ang), 236, 530)))
            arms.append(piece)
        G["asterisk"] = add(*arms), 472
        n = s * .8
        G["numbersign"] = add(slant(128, 0, 232, CAP, n), slant(364, 0, 468, CAP, n), box(48, 448, 628, 448 + t * .84), box(22, 204, 602, 204 + t * .84)), 650
        pc = ring(36, 330, 376 + g * .3, CAP + OV, s * .88, t * .82)
        pw = 836 + g * .8
        G["percent"] = add(pc, turn(pc, pw, CAP), slant(pw * .25, 0, pw * .75 - s * .8, CAP, s * .8)), pw
        hb = -OV + t / 2
        G["ampersand"] = add(sub(stroke((622 + g * .3, 398), s * .92, ((612, 200), (480, hb), (270, hb), t), ((50 + s / 2, hb), (50 + s / 2, 188), s),
                                        ((50 + s / 2, 370), (442 + g * .2, 380), (442 + g * .2, 556), s * .94), ((442 + g * .2, ht), (308, ht), t),
                                        ((164 + g * .1, ht), (164 + g * .1, 560), s * .94), ((164 + g * .1, 430), (380, 250), (690 + g * .4, -46), s * 1.02)),
                                 box(480, -200, 999, 0))), 706 + g * .5
        ring_ = sub(ring(44, -176, 896, 706, s * .74, t * .76), box(640, -300, 999, 236))
        G["at"] = add(ring_, ring(258, 84, 600, 470, s * .84, t * .82), box(600 - s * .8, 200, 600, 460),
                      stroke((600 - s * .4, 206), s * .8, ((600 - s * .4, 84 + t * .4), (706, 84 + t * .4), t * .76), ((896 - s * .37, 84 + t * .4), (896 - s * .37, 266), s * .74))), 940
        G["grave"] = move(self.M["gravecomb"], 170), 340
        sh, _ = G["S"]
        G["dollar"] = add(move(sh, -6 - g * .2, 0, .98, 1), box(286 - o * .9, CAP - 20, 286 + o * .9, CAP + 92), box(286 - o * .9, -92, 286 + o * .9, 20)), FIG
        G["Euro"] = add(move(G["C"][0], 64, 0, .84, 1), box(20, 400, 430, 400 + t * .8), box(20, 312 - t * .8, 410, 312)), FIG
        lx = 178 - g * .3
        lira = add(box(lx, 0, lx + s + 2, CAP), clip(stroke((530 - s / 2, 330), s + 2, ((530 - s / 2, t / 2), (lx + s, t / 2), t)), x0=lx))
        G["uni20BA"] = add(lira, *(poly((52, y), (52, y + t * .92), (432, y + 164 + t * .92), (432, y + 164)) for y in (290 - g * .2, 432 - g * .02))), FIG
        G["sterling"] = add(clip(stroke((540, ht - 60), t, ((460, ht - 16), (400, ht), (346, ht), t), ((174, ht), (174, 530), s + 2),
                                        ((174, 400), (234, 330), (196, 160), s * .96), ((186, 110), (156, 70), (96, 30), s * .9)), x1=488),
                            box(60, 320, 414, 320 + t * .9), box(64, 0, 508, t)), FIG
        G["sterling"] = clip(G["sterling"][0], y0=0), FIG
        G["yen"] = add(move(G["Y"][0], 286 - G["Y"][1] / 2, 0), box(96, 214, 476, 214 + t * .74), box(96, 214 + t * 1.36, 476, 214 + t * 2.1)), FIG
        z = t * .62
        gl = poly((230, 76), (230 + z, 76 + z), (96 + z * 1.6, 270), (230 + z, 464 - z), (230, 464), (54, 270 + z * .4), (54, 270 - z * .4))
        G["guilsinglleft"] = gl, 340
        G["guilsinglright"] = flip(gl, 340), 340
        G["guillemotleft"] = add(gl, move(gl, 208 + g * .3)), 548 + g * .3
        G["guillemotright"] = flip(G["guillemotleft"][0], 548 + g * .3), 548 + g * .3
        G["degree"] = ring(48, 404, 370, CAP + OV, s * .8, t * .8), 418

    def special(self):
        G, s, t, c, h, g = self.G, self.s, self.t, self.c, self.h, self.g
        ex = 386 + g * .4
        E, ew = G["E"]
        ax = 92 - g * .26 + ex
        G["AE"] = add(move(E, ex), limb(8, 0, c * .92, ax - c * .25, CAP, c * .62), box(16 + (ax - c * .25) * (186 + h * .94) / CAP, 186, ax + 10, 186 + h * .94),
                      box(ax - c * .2, CAP - h, ax + 40, CAP)), ex + ew
        e, w = G["e"]
        G["ae"] = add(self.ae, move(e, 296 + g * .3)), 296 + g * .3 + w
        G["OE"] = add(clip(ring(54 - g * .12, 0, 722 + g * .4, CAP, c + 4, h), x1=386), box(385, CAP - h, 480 + g, CAP), box(385, 0, 480 + g, h), move(E, 324 + g * .2)), 324 + g * .2 + ew
        o, ow = G["o"]
        G["oe"] = add(o, move(e, ow - 48 - s + g * .3)), ow - 48 - s + g * .3 + w
        G["Oslash"] = add(G["O"][0], slant(112, -36, 598 + g * .3, CAP + 36, c * .74)), G["O"][1]
        G["oslash"] = add(o, slant(70, -44, 458 + g * .3, XH + 44, s * .72)), ow
        x = 82 - g * .22
        ta, hb = ASC + 8 - t / 2, -OV + t / 2
        r1, r2 = 470 + g * .3, 552 + g * .45
        G["germandbls"] = add(box(x, 0, x + s, 541),
                              stroke((x + s / 2, 540), s, ((x + s / 2, ta), (x + s / 2 + 176, ta), t), ((r1 - s / 2, ta), (r1 - s / 2, 612), s * .94),
                                     ((r1 - s / 2, 520), (r1 - 150, 500), (r1 - 150, 432), s * .86), ((r1 - 150, 352), (r2 - s / 2, 330), (r2 - s / 2, 158), s * .96),
                                     ((r2 - s / 2, hb), (r2 - 172, hb), t), ((r2 - 220, hb), (r2 - 256, hb + 6), (r2 - 300, hb + 22), t))), r2 + 44
        G["germandbls"] = sub(G["germandbls"][0], box(x + s, -99, r2 - 290, 200)), G["germandbls"][1]
        k = t * .84
        G["Eth"] = add(move(G["D"][0], 14), box(16, CAP / 2 - k / 2, 344, CAP / 2 + k / 2)), G["D"][1] + 14
        d, dw = G["d"]
        G["dcroat"] = add(d, box(dw - 330, 620, dw + 4, 620 + k * .84)), dw
        L, lw = G["L"]
        G["Lslash"] = add(move(L, 14), poly((6, 268), (6, 268 + k), (330, 424 + k), (330, 424))), lw + 14
        l, llw = G["l"]
        G["lslash"] = add(move(l, 14), poly((4, 300), (4, 300 + k), (250 + g * .4, 420 + k), (250 + g * .4, 420))), llw + 14
        H, hw = G["H"]
        G["Hbar"] = add(H, box(16, 530, hw - 16, 530 + k)), hw
        hh, hhw = G["h"]
        G["hbar"] = add(hh, box(6, 620, 326 + g * .4, 620 + k * .84)), hhw
        xc = 92 - g * .26
        pr = 530 + g * .5
        G["Thorn"] = add(box(xc, 0, xc + c, CAP), box(xc, 574 - h, 312, 574), box(xc, 150, 312, 150 + h), bowl(296, 150, pr, 574, c, h)), pr + 44
        p, pw = G["p"]
        G["thorn"] = add(p, box(pw - (48 - g * .15 + s + 284 - g * .24) - s, DESC, pw - (48 - g * .15 + s + 284 - g * .24), ASC)), pw
        G["eth"] = add(ring(48 - g * .15, -OV, ow - 48 + g * .15, 470, s + 2, t),
                       stroke((150, 744), t * 1.04, ((330, 660), (ow - 48 - s / 2, 500), (ow - 48 + g * .15 - s / 2 - 1, 236), s + 2)),
                       poly((120, 560), (120 + k * .3, 560 + k), (450, 716 + k * .3), (450 + k * .2, 716 - k * .7))), ow
        T, tw = G["T"]
        G["Tbar"] = add(T, box(tw / 2 - 170, 330, tw / 2 + 170, 330 + k)), tw
        tt, ttw = G["t"]
        G["tbar"] = add(tt, box(16, 262, 330 + g * .4, 262 + k * .84)), ttw

    # Where a mark's middle goes on a letter, when that is not the letter's middle.
    def axis(self, base, below):
        g, s, c, adv = self.g, self.s, self.c, self.G[base][1]
        stem, cap = 82 - g * .22 + s / 2, 92 - g * .26 + c / 2
        if below:
            return {"a": adv - stem - 4, "e": adv * .6, "A": adv - 66, "E": adv * .72, "u": adv - stem, "l": stem + 26, "L": 300,
                    "r": stem, "f": 96 + s / 2, "t": adv * .6, "c": adv * .54, "C": adv * .55, "s": adv / 2, "S": adv / 2}.get(base, adv / 2)
        return {"h": stem, "b": stem, "k": stem, "l": stem, "d": adv - stem, "t": 96 + s / 2, "E": 312, "F": 306, "L": cap, "J": 218 + c / 2,
                "R": 304, "P": 310, "B": 310, "D": 336, "r": 236, "f": 236, "G": 372 + g * .1, "C": 372 + g * .1, "c": 302 + g * .1,
                "a": 262 + g * .1, "g": 262, "e": adv * .5}.get(base, adv / 2)


COMBINING = {
    0x300: "gravecomb", 0x301: "acutecomb", 0x302: "circumflex", 0x303: "tilde", 0x304: "macron", 0x306: "breve",
    0x307: "dotabove", 0x308: "dieresis", 0x309: "hook", 0x30A: "ring", 0x30B: "dblacute", 0x30C: "caron",
    0x31B: "horn", 0x323: "dotbelow", 0x326: "commabelow", 0x327: "cedilla", 0x328: "ogonek", 0x331: "macronbelow",
}
BELOW = {"dotbelow", "cedilla", "commabelow", "ogonek", "macronbelow"}
TOUCHING = {"cedilla", "ogonek", "horn"}     # run into the letter: drawn as one outline with it


def composed(D):
    """Every accented Latin letter whose base and marks are drawn here:
    code point -> (base, advance, [(mark, x, y)])."""
    out = {}
    for cp in [*range(0xC0, 0x250), *range(0x1E00, 0x1F00)]:
        ch = chr(cp)
        nfd = unicodedata.normalize("NFD", ch)
        base, kinds = nfd[0], [COMBINING.get(ord(c)) for c in nfd[1:]]
        if not kinds or None in kinds or not ("a" <= base <= "z" or "A" <= base <= "Z"):
            continue
        name = "dotless" + base if base in "ij" and any(k not in BELOW for k in kinds) else base
        adv, top, marks = D.G[name][1], 0, []
        for kind in kinds:
            if ch in "ďľťĽ":                         # a caron beside a tall letter is an apostrophe
                px = {"ď": adv - 6, "ľ": 82 + D.s + 66, "ť": adv - 34, "Ľ": 320}[ch]
                marks.append(("apostrophe", px, 0))
                adv += {"ď": 84 + D.g * .5, "ľ": 40 + D.g * .5, "ť": 40 + D.g * .4, "Ľ": 0}[ch]
            elif ch == "ģ":                          # its comma turns over and goes on top
                marks.append(("commaabove", D.axis("g", False), 0))
            elif kind == "horn":
                edge = D.G[base][0].bounds[2]
                marks.append((kind, edge - (8 if base in "uU" else 62) + (30 if base in "uU" else 0), (XH if base in "ou" else CAP) - (6 if base in "uU" else 60)))
            elif kind in BELOW:
                if kind == "cedilla" and base in "GKLNRgklnr":
                    kind = "commabelow"               # Latvian letters: named cedilla, drawn as a comma
                deep = base in "gpqy" and kind != "ogonek"
                marks.append((kind, D.axis(base, True) if base not in "iIjJ" else adv / 2, DESC if deep else 0))
            else:
                high = base.isupper() or base in "bdfhklt"
                lift = (CAP if base.isupper() else ASC) - XH - 10 if high else 0
                at = adv / 2 if base in "ij" else D.axis(base, False)
                b = D.M[kind].bounds
                marks.append((kind, at, lift + top))
                top += b[3] - b[1] + 26
        out[cp] = (name, adv, marks)
    return out


SPECIAL = {  # letters that are not a base and a mark
    0xC6: "AE", 0xE6: "ae", 0x152: "OE", 0x153: "oe", 0xD8: "Oslash", 0xF8: "oslash", 0xDF: "germandbls",
    0xD0: "Eth", 0x110: "Eth", 0x111: "dcroat", 0x141: "Lslash", 0x142: "lslash", 0x126: "Hbar", 0x127: "hbar",
    0xDE: "Thorn", 0xFE: "thorn", 0xF0: "eth", 0x166: "Tbar", 0x167: "tbar", 0x131: "dotlessi", 0x237: "dotlessj",
}
NAMES = {
    "!": "exclam", '"': "quotedbl", "#": "numbersign", "$": "dollar", "%": "percent", "&": "ampersand",
    "'": "quotesingle", "(": "parenleft", ")": "parenright", "*": "asterisk", "+": "plus", ",": "comma", "-": "hyphen",
    ".": "period", "/": "slash", ":": "colon", ";": "semicolon", "<": "less", "=": "equal", ">": "greater",
    "?": "question", "@": "at", "[": "bracketleft", "\\": "backslash", "]": "bracketright", "^": "asciicircum",
    "_": "underscore", "`": "grave", "{": "braceleft", "|": "bar", "}": "braceright", "~": "asciitilde",
    "¡": "exclamdown", "¿": "questiondown", "«": "guillemotleft", "»": "guillemotright", "·": "periodcentered",
    "×": "multiply", "÷": "divide", "°": "degree", "£": "sterling", "¥": "yen", "€": "Euro", "₺": "uni20BA",
    "–": "endash", "—": "emdash", "‘": "quoteleft", "’": "quoteright", "‚": "quotesinglbase", "“": "quotedblleft",
    "”": "quotedblright", "„": "quotedblbase", "…": "ellipsis", "•": "bullet", "‹": "guilsinglleft",
    "›": "guilsinglright", "−": "minus", "\u2010": "hyphen", "\u2011": "hyphen", "\u00ad": "hyphen",
}
NAMES.update(zip("0123456789", "zero one two three four five six seven eight nine".split()))
NAMES.update({ch: ch for ch in "ABCDEFGHIJKLMNOPQRSTUVWXYZabcdefghijklmnopqrstuvwxyz"})

# Pairs whose shapes leave a hole between them: (left letters, right letters, units).
A_, O_ = "AÀÁÂÃÄÅĂĀĄ", "aceoqdgsöôóòşéèêëâáàçğ"
KERN = [
    (A_, "VWYÝŸ", -44), (A_, "TŤŢȚ", -52), ("VWYÝŸ", A_, -44), ("TŤŢȚ", A_, -52), ("TŤŢȚ", O_ + "uyrmnpzvwxüûúùış", -46),
    ("YÝŸ", O_ + "uüıp", -44), ("V", O_ + "uü", -22), ("W", O_, -14), ("P", A_, -52), ("PTVWYF", ".,…", -80),
    ("LĹŁ", "TVWYÝŸ", -56), ("LĹŁA", "’”\"'", -60), ("F", "aeo" + A_ + "öâ", -26), ("vwy", ".,…", -44), ("r", ".,…", -46),
    (A_, "vwy", -14), ("RK", "TVWYvwy", -12), ("K", "OÖCÇGĞoöcçeé", -18), ("’", "sşS", -24), ("k", "oöcçeéadgğ", -12),
]


# --- the font ---------------------------------------------------------------------------

def glyf(shape, r=0):
    shape = pathops.Path(shape)
    shape.simplify(fix_winding=True, keep_starting_points=False)
    if r:
        shape = soften(shape, r)
    pen = TTGlyphPen(None)
    # TrueType outer contours run clockwise; pathops makes them counter-clockwise.
    shape.draw(Cu2QuPen(pen, 0.7, reverse_direction=True))
    return pen.glyph()


def build(D, style, noto):
    font = TTFont(noto)
    out = os.path.join(FONTS, f"KilimSans-{style}.ttf")
    before = set(font.getBestCmap())
    combined = composed(D)
    ours = {**{ord(ch): n for ch, n in NAMES.items()}, **SPECIAL}
    opts = subset.Options(hinting=False, layout_features=["kern", "mark", "mkmk", "ccmp", "locl"], notdef_outline=True, legacy_kern=False)
    keep = subset.Subsetter(opts)
    keep.populate(unicodes=[cp for cp in before if cp not in ours and cp not in combined and cp not in (0x20, 0xA0)])
    keep.subset(font)

    glyphs, hmtx, cmap = font["glyf"], font["hmtx"], {}
    order = font.getGlyphOrder()
    new = []

    def put(name, glyph, adv):
        if name not in new:
            new.append(name)
            font.setGlyphOrder(order + new)
            glyphs[name] = glyph
            glyph.recalcBounds(glyphs)
            hmtx[name] = (round(adv), glyph.xMin if glyph.numberOfContours else 0)
        return name

    put("kilim.space", glyf(pathops.Path()), 254)
    cmap[0x20] = cmap[0xA0] = "kilim.space"
    for name, (shape, adv) in D.G.items():
        put("kilim." + name, glyf(shape, D.soft), adv)
    r = D.dot * .8
    tick = poly((-r * .5, ASC), (r * .9, ASC), (r * .3, 556), (-r * .5, 556))
    pieces = {**D.M, "apostrophe": tick, "commaabove": move(turn(D.M["commabelow"], 0, 0), 0, 526)}
    for name, shape in pieces.items():
        if name not in TOUCHING:
            put("kilim.mark." + name, glyf(shape, D.soft), 0)
    for cp, name in ours.items():
        cmap[cp] = "kilim." + name
    for cp, (base, adv, marks) in combined.items():
        name = f"kilim.{cp:04X}"
        if any(kind in TOUCHING for kind, _, _ in marks):
            shape = add(D.G[base][0], *(move(pieces[k], x, y) for k, x, y in marks))
            put(name, glyf(shape, D.soft), adv)
        else:
            pen = TTGlyphPen({n: None for n in font.getGlyphOrder()})
            pen.addComponent("kilim." + base, (1, 0, 0, 1, 0, 0))
            for kind, x, y in marks:
                pen.addComponent("kilim.mark." + kind, (1, 0, 0, 1, round(x), round(y)))
            put(name, pen.glyph(), adv)
        cmap[cp] = name
    for table in font["cmap"].tables:
        if table.isUnicode():
            table.cmap.update(cmap)
    kerning(font, cmap)
    missing = before - set(font.getBestCmap())
    assert not missing, f"Noto Sans has these and the new font does not: {sorted(map(hex, missing))}"
    widths = {hmtx[cmap[ord(ch)]][0] for ch in "0123456789"}
    assert widths == {FIG}, f"figures are not one width: {widths}"
    # Canvas#known_ink in kilim/canvas.iyi counts on this instead of asking the platform.
    drawn, line = font.getGlyphSet(), font["hhea"]
    for cp, name in font.getBestCmap().items():
        pen = BoundsPen(drawn)
        drawn[name].draw(pen)
        if 0x20 <= cp < 0x180 and pen.bounds:
            x0, y0, x1, y1 = pen.bounds
            fits = x0 >= -60 and x1 <= hmtx[name][0] + 60 and y0 >= line.descent and y1 <= line.ascent
            assert fits, f"U+{cp:04X} reaches too far out: {pen.bounds}"

    names = font["name"]
    for rec in list(names.names):
        names.removeNames(nameID=rec.nameID)
    for nid, text in {
        0: "Copyright 2026 The kilim authors (https://github.com/Tuntii/kilim). Greek, Cyrillic and symbols: "
           "Copyright 2022 The Noto Project Authors (https://github.com/notofonts/latin-greek-cyrillic)",
        1: FAMILY, 2: style, 3: f"{VERSION};KilimSans-{style}", 4: FAMILY if style == "Regular" else f"{FAMILY} {style}",
        5: f"Version {VERSION}", 6: f"KilimSans-{style}",
        13: "This Font Software is licensed under the SIL Open Font License, Version 1.1.",
        14: "https://openfontlicense.org",
    }.items():
        names.setName(text, nid, 3, 1, 0x409)
        names.setName(text, nid, 1, 0, 0)
    font["head"].fontRevision = float(VERSION)
    # Fixed dates: the same source gives the same file.
    font["head"].created = font["head"].modified = 3849984000
    font.recalcTimestamp = False
    font["OS/2"].achVendID = "KILM"
    font["OS/2"].xAvgCharWidth = round(sum(a for a, _ in hmtx.metrics.values()) / len(hmtx.metrics))
    font.save(out)
    print(f"{out}: {os.path.getsize(out) // 1024} KB, {len(font.getBestCmap())} characters, {len(combined)} composed")


def kerning(font, cmap):
    pairs = {}
    for left, right, value in KERN:
        for a in left:
            for b in right:
                if ord(a) in cmap and ord(b) in cmap:
                    pairs.setdefault((cmap[ord(a)], cmap[ord(b)]), value)
    builder = PairPosBuilder(font, None)
    for (a, b), value in sorted(pairs.items()):
        v = ValueRecord()
        v.XAdvance = value
        builder.addGlyphPair(None, a, v, b, None)
    gpos = font["GPOS"].table
    gpos.LookupList.Lookup.append(builder.build())
    gpos.LookupList.LookupCount = len(gpos.LookupList.Lookup)
    kern = {id(r.Feature): r.Feature for r in gpos.FeatureList.FeatureRecord if r.FeatureTag == "kern"}
    assert kern, "Noto Sans has a kern feature to join"
    for f in kern.values():
        f.LookupListIndex.append(gpos.LookupList.LookupCount - 1)
        f.LookupCount = len(f.LookupListIndex)


WEIGHTS = {
    "Regular": dict(s=88, t=75, c=95, h=79, soft=13, dot=59),
    "Bold": dict(s=140, t=108, c=150, h=114, soft=16, dot=81),
}

if __name__ == "__main__":
    build(Drawing(**WEIGHTS["Regular"]), "Regular", os.path.join(FONTS, "NotoSans-Regular.ttf"))
    build(Drawing(**WEIGHTS["Bold"]), "Bold", sys.argv[1])
