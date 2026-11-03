#!/usr/bin/env python3
"""Check a parity solver on AIGER safety games against the realizability status in each game's comments.

Usage: check_aiger.py <solver> <folder>

Every .aag/.aig file in the folder must carry the SYNTCOMP status line
"STATUS : realizable" or "STATUS : unrealizable" in its comment section.
Realizable means the controller (player 0) wins: the solver's initial winner is 0.
"""

import json
import os
import re
import subprocess
import sys

solver, folder = sys.argv[1:]
failures = 0
games = sorted(name for name in os.listdir(folder) if name.endswith((".aag", ".aig")))
for name in games:
    path = os.path.join(folder, name)
    with open(path, "rb") as f:
        status = re.search(rb"^STATUS : (realizable|unrealizable)$", f.read(), re.MULTILINE)
    if not status:
        print(f"{name}: no STATUS line")
        failures += 1
        continue
    expected = 0 if status.group(1) == b"realizable" else 1
    result = subprocess.run([solver, "-f", "json", path], capture_output=True, text=True)
    if result.returncode != 0:
        print(f"{name}: exit {result.returncode}: {result.stderr.strip()}")
        failures += 1
        continue
    winner = json.loads(result.stdout)["solution"]["initial_winner"]
    if winner != expected:
        print(f"{name}: initial winner {winner}, expected {expected} ({status.group(1).decode()})")
        failures += 1
print(f"{len(games) - failures} of {len(games)} games pass")
sys.exit(1 if failures or not games else 0)
