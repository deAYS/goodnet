#!/usr/bin/env python3
"""Compare two builds of bench/core.iyi on this machine; exit 1 when the second is slower.

Usage: scripts/bench_compare.py BASE HEAD [ROUNDS]
       scripts/bench_compare.py --self-test

Runs the two programs in turn, ROUNDS times each (5 by default), and compares, case by
case, the medians of the medians they print. Only numbers taken side by side can be
compared: from one CI runner to the next the same code differs up to four times.
"""

import re
import statistics
import subprocess
import sys

# A case is slower when it takes more than both of these longer. Of 20 runners that
# compared the same code with itself, none came near: +6 % at most among differences of
# 0.05 ms, and +69 % of 0.016 ms, which is what MIN_MS is for.
RATIO = 1.30
MIN_MS = 0.05


def cases(output):
    """{(case, rows): median ms} from the Markdown tables a benchmark prints."""
    rows = re.findall(r"^\| (.+?) \| (\d+) \| ([\d.]+) \|", output, re.M)
    return {(name, int(n)): float(ms) for name, n, ms in rows}


def slower(base, head):
    return head > base * RATIO and head - base > MIN_MS


def measure(programs, rounds):
    """The median of each case of each program, over `rounds` runs in alternating order."""
    runs = [[], []]
    for i in range(rounds):
        for p in (0, 1) if i % 2 == 0 else (1, 0):
            out = subprocess.run([programs[p]], check=True, stdout=subprocess.PIPE, text=True)
            runs[p].append(cases(out.stdout))
    return [{c: statistics.median(r[c] for r in rs) for c in rs[0]} for rs in runs]


def compare(base, head):
    """The Markdown report and the number of slower cases."""
    both = [c for c in head if c in base]
    if not both:
        raise SystemExit("the two programs have no case in common")
    lines = ["| case | rows | before ms | after ms | change | |", "|---|---:|---:|---:|---:|---|"]
    bad = 0
    for c in both:
        b, h = base[c], head[c]
        is_slower = slower(b, h)
        bad += is_slower
        change = f"{(h / b - 1) * 100:+.0f} %" if b else ""
        lines.append(f"| {c[0]} | {c[1]} | {b:.3f} | {h:.3f} | {change} | {'**slower**' if is_slower else ''} |")
    return "\n".join(lines), bad


def self_test():
    table = "### Core\n\n| case | rows | median ms | p95 ms | runs |\n|---|---:|---:|---:|---:|\n"
    got = cases(table + "| a (b) | 100 | 0.025 | 0.03 | 200 |\n| c | 1000 | 7.5 | 17.7 | 175 |\n")
    assert got == {("a (b)", 100): 0.025, ("c", 1000): 7.5}, got
    assert slower(1.0, 1.31) and not slower(1.0, 1.29)
    assert not slower(0.02, 0.06), "a big ratio of a tiny time"
    assert not slower(10.0, 9.0)
    assert compare({("a", 1): 1.0, ("gone", 1): 1.0}, {("a", 1): 2.0, ("new", 1): 9.0})[1] == 1
    print("self-test ok")


def main(args):
    if args == ["--self-test"]:
        return self_test()
    if len(args) not in (2, 3):
        raise SystemExit(__doc__)
    rounds = int(args[2]) if len(args) == 3 else 5
    report, bad = compare(*measure(args[:2], rounds))
    print(f"## Speed before and after (median of {rounds} runs each)\n\n{report}\n")
    if bad:
        print(f"{bad} cases are more than {RATIO - 1:.0%} and {MIN_MS} ms slower.")
        return 1
    print(f"No case is more than {RATIO - 1:.0%} and {MIN_MS} ms slower.")


if __name__ == "__main__":
    sys.exit(main(sys.argv[1:]))
