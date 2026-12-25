"""Draws assets/readme/performance-{light,dark}.svg: the time one action takes in a
10 000-row kilim app, on a log scale against one frame at 60 Hz.

The numbers are bench/core.iyi's medians for 10 000 rows (iyi run --release, Linux
x86-64), the best of three runs on 2026-12-20, divided per action where the bench
times a batch (100 pointer moves, 50 or 10 keystrokes).

    python3 scripts/perf_chart.py [assets/readme]
"""

import math
import os
import sys

ROWS = [
    # (action, ms per action)
    ("Window resized: everything laid out again", 2.291),
    ("One row's text changed, then a frame", 0.509),
    ("Keystroke in a 10 000-line text area", 0.238),
    ("Keystroke in a text box, then a frame", 0.108),
    ("A frame where nothing changed", 0.085),
    ("10 000-row list view drawn", 0.003),
    ("Pointer moved: hit test and hover", 0.002),
]
BUDGET = 16.7
LO, HI = 0.001, 100.0

THEMES = {
    "light": {"text": "#191919", "muted": "#666666", "grid": "#e5e5e5", "bar": "#257de0"},
    "dark": {"text": "#efefef", "muted": "#9c9c9c", "grid": "#30363d", "bar": "#338ced"},
}

W = 760
LABEL_W = 290
PLOT_X = LABEL_W + 10
PLOT_W = 380
BAR_H = 18
ROW_H = 34
TOP = 44
FONT = "-apple-system, 'Segoe UI', 'Noto Sans', Helvetica, Arial, sans-serif"


def x(v):
    return PLOT_X + (math.log10(v) - math.log10(LO)) / (math.log10(HI) - math.log10(LO)) * PLOT_W


def fmt(v):
    return f"{v:.3f}".rstrip("0").rstrip(".") + " ms" if v < 1 else f"{v:.1f} ms"


def svg(t):
    h = TOP + len(ROWS) * ROW_H + 52
    out = [
        f'<svg xmlns="http://www.w3.org/2000/svg" width="{W}" height="{h}" viewBox="0 0 {W} {h}" '
        f'font-family="{FONT}" role="img" aria-labelledby="t d">',
        '<title id="t">How long an action takes in a 10 000-row kilim app</title>',
        '<desc id="d">' + "; ".join(f"{a}: {fmt(v)}" for a, v in ROWS) +
        f"; one frame at 60 Hz is {BUDGET} ms.</desc>",
    ]
    base = TOP + len(ROWS) * ROW_H
    # Decade grid and axis labels, recessive.
    for k in range(int(math.log10(LO)), int(math.log10(HI)) + 1):
        v = 10.0 ** k
        gx = x(v)
        out.append(f'<line x1="{gx:.1f}" y1="{TOP - 6}" x2="{gx:.1f}" y2="{base}" stroke="{t["grid"]}" stroke-width="1"/>')
        label = f"{v:g} ms".replace("0.001", "0.001")
        out.append(f'<text x="{gx:.1f}" y="{base + 18}" font-size="12" fill="{t["muted"]}" text-anchor="middle">{label}</text>')
    # The frame budget.
    bx = x(BUDGET)
    out.append(f'<line x1="{bx:.1f}" y1="{TOP - 14}" x2="{bx:.1f}" y2="{base}" stroke="{t["muted"]}" stroke-width="1.5" stroke-dasharray="4 4"/>')
    out.append(f'<text x="{bx - 6:.1f}" y="{TOP - 20}" font-size="12" fill="{t["muted"]}" text-anchor="end">one frame at 60 Hz: {BUDGET} ms</text>')
    for i, (action, v) in enumerate(ROWS):
        y = TOP + i * ROW_H + (ROW_H - BAR_H) / 2
        x0, x1 = x(LO), x(v)
        r = min(4, (x1 - x0) / 2)
        # Square at the baseline, a 4 px rounded end.
        out.append(
            f'<path d="M{x0:.1f},{y:.1f} H{x1 - r:.1f} Q{x1:.1f},{y:.1f} {x1:.1f},{y + r:.1f} '
            f'V{y + BAR_H - r:.1f} Q{x1:.1f},{y + BAR_H:.1f} {x1 - r:.1f},{y + BAR_H:.1f} H{x0:.1f} Z" fill="{t["bar"]}"/>'
        )
        out.append(f'<text x="{LABEL_W}" y="{y + BAR_H / 2 + 4.5:.1f}" font-size="13" fill="{t["text"]}" text-anchor="end">{action}</text>')
        out.append(f'<text x="{x1 + 8:.1f}" y="{y + BAR_H / 2 + 4.5:.1f}" font-size="13" font-weight="600" fill="{t["text"]}">{fmt(v)}</text>')
    out.append(
        f'<text x="{PLOT_X}" y="{base + 40}" font-size="12" fill="{t["muted"]}">'
        "Release build, Linux x86-64, best of 3 runs of bench/core.iyi; log scale.</text>"
    )
    out.append("</svg>")
    return "\n".join(out) + "\n"


def main():
    dst = sys.argv[1] if len(sys.argv) > 1 else "assets/readme"
    for name, t in THEMES.items():
        path = os.path.join(dst, f"performance-{name}.svg")
        with open(path, "w", encoding="utf-8") as f:
            f.write(svg(t))
        print(path)


if __name__ == "__main__":
    main()
