#!/usr/bin/env python3
"""Usage: check_probabilities.py <generator> <work dir> <generator arguments...>

Generates games with the given arguments and checks the probabilities written, as the validator does
(graphs::probability_utilities::ProbabilityValidator): each is in (0, 1], and those of each vertex sum to 1
within 1e-5.
"""

import re
import shutil
import subprocess
import sys
from collections import defaultdict
from pathlib import Path

generator, work_dir, *args = sys.argv[1:]
work = Path(work_dir)
shutil.rmtree(work, ignore_errors=True)
proc = subprocess.run([generator, "-o", str(work), *args], capture_output=True, text=True)
if proc.returncode != 0:
    sys.exit(f"generator failed with exit code {proc.returncode}: {proc.stderr.strip()}")

edge = re.compile(r"^(\w+)\s*->\s*\w+\s*\[.*probability=([^,\]\s]+)", re.M)
failures = []
games = sorted(work.glob("*.dot"))
for game in games:
    sums = defaultdict(float)
    for source, probability in edge.findall(game.read_text()):
        p = float(probability)
        if not 0 < p <= 1:
            failures.append(f"{game.name}: probability {probability} on an edge from {source}")
        sums[source] += p
    failures += [f"{game.name}: probabilities from {v} sum to {s}" for v, s in sums.items() if abs(s - 1) > 1e-5]

print("\n".join(failures) or f"OK ({len(games)} games)")
sys.exit(1 if failures or not games else 0)
