#!/usr/bin/env python3
"""Fail if tests/regressions/ holds a game the solver checks would not read.

The checks read only <root>/<game type>/*.dot|*.gv for the game types given on
the command line, so anything else under <root> would be silently skipped.
"""

import sys
from pathlib import Path

root, game_types = Path(sys.argv[1]), set(sys.argv[2:])
problems = []
for entry in sorted(root.iterdir()):
    if entry.is_file():
        if entry.name != "README.md":
            problems.append(f"{entry}: files belong in a game-type directory")
    elif entry.name not in game_types:
        problems.append(f"{entry}: not read by the checks (expected one of {', '.join(sorted(game_types))})")
    else:
        for item in sorted(entry.iterdir()):
            is_game = item.is_file() and item.suffix in (".dot", ".gv")
            if not is_game:
                problems.append(f"{item}: not read by the checks (games must be *.dot or *.gv files)")
for problem in problems:
    print(problem)
sys.exit(1 if problems else 0)
