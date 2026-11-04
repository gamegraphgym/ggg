#!/usr/bin/env python3
"""Check that a parity solver on BDDs stops with exit code 4 and a clear message when its BDD memory is full.

Usage: check_bdd_memory.py <solver> <game>

The game is SYNTCOMP's mult16.aag: the environment picks two 16-bit numbers and the controller must
output their 32-bit product. Its BDDs overflow even --bdd-memory 512, so 16 is far from enough.
"""

import subprocess
import sys

solver, game = sys.argv[1:3]
result = subprocess.run([solver, "--bdd-memory", "16", game], capture_output=True, text=True, timeout=600)
if result.returncode != 4 or "--bdd-memory" not in result.stderr:
    print(f"exit {result.returncode}, expected 4; stderr: {result.stderr.strip()[-500:]}")
    sys.exit(1)
