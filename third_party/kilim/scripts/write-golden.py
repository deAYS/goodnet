#!/usr/bin/env python3
"""Records test/look_golden.iyi from the current look (after an intended change of look).

Run from the repository root: python3 scripts/write-golden.py
"""
import os
import subprocess

env = dict(os.environ, KILIM_GOLDEN_WRITE="1")
out = subprocess.run(["iyi", "run", "test/look_golden_test.iyi"], env=env, check=True,
                     capture_output=True, text=True, encoding="utf-8").stdout


def lit(s):
    s = s.replace("\\", "\\\\").replace('"', '\\"').replace("#{", "\\#{")
    return '"' + s + '"'


lines = [l for l in out.splitlines() if l.strip()]
with open("test/look_golden.iyi", "w", encoding="utf-8", newline="\n") as f:
    f.write("# Recorded by scripts/write-golden.py: what every widget draws with no stylesheet.\n\n")
    f.write("module test/look_golden\n\npub GOLDEN = [\n")
    for l in lines:
        f.write("  " + lit(l) + ",\n")
    f.write("] of String\n")
print(f"{len(lines)} lines")
