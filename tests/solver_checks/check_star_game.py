#!/usr/bin/env python3
"""Usage: check_star_game.py <solver> [n]

Performance smoke test (issue #61): run <solver> on a star game in which a player-0 vertex u
has edges to n player-1 vertices t<i> (priority 1, self-loop) and to one escape vertex zz
(priority 0, self-loop) listed after them; with priorities 0 and 1 it is also a Büchi game.
An attractor that rescans u's out-edges for each target takes quadratic time, which the
test's timeout catches.
"""

import subprocess
import sys

solver, n = sys.argv[1], int(sys.argv[2]) if len(sys.argv) > 2 else 10000
lines = ["digraph G {", 'u [name="u", player=0, priority=0];']
for i in range(n):
    lines += [f't{i} [name="t{i}", player=1, priority=1];', f"t{i} -> t{i};", f"u -> t{i};"]
lines += ['zz [name="zz", player=0, priority=0];', "zz -> zz;", "u -> zz;", "}"]
sys.exit(subprocess.run([solver, "-"], input="\n".join(lines), text=True, stdout=subprocess.DEVNULL).returncode)
