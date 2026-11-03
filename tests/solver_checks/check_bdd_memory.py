#!/usr/bin/env python3
"""Check that a parity solver on BDDs stops with exit code 4 and a clear message when its BDD memory is full.

Usage: check_bdd_memory.py <solver>

The game is a random parity game on 2^17 vertices with two distinct random successors each (fixed
seed). Its edges, as a BDD over the 2 x 17 bits of source and target, have no structure to share: far
more nodes than --bdd-memory 16 holds.
"""

import random
import subprocess
import sys

solver = sys.argv[1]
rng = random.Random(1)
n = 1 << 17
lines = ["digraph full {"]
lines += [f'v{v} [name="v{v}", player={rng.randrange(2)}, priority={rng.randrange(8)}];' for v in range(n)]
lines += [f'v{v} -> v{w};' for v in range(n) for w in rng.sample(range(n), 2)]
lines.append("}")
game = "\n".join(lines) + "\n"
result = subprocess.run([solver, "--bdd-memory", "16", "-"], input=game, capture_output=True, text=True, timeout=600)
if result.returncode != 4 or "--bdd-memory" not in result.stderr:
    print(f"exit {result.returncode}, expected 4; stderr: {result.stderr.strip()[-500:]}")
    sys.exit(1)
