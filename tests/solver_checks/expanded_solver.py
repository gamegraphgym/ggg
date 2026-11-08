#!/usr/bin/env python3
"""A solver command line for check_aiger.py and check_hoa.py that solves a game explicitly.

Usage: GGG_EXPAND=<ggg_parity_expand> GGG_EXPLICIT_SOLVER=<parity solver> expanded_solver.py -f json <game>

Expands the AIGER or extended-HOA game with ggg_parity_expand, solves the result with the explicit solver and prints
{"solution": {"initial_winner": w}}, w being the winner of the expanded game's vertex "init". A failing step's exit
code and message are passed on.
"""

import json
import os
import subprocess
import sys
import tempfile


def step(command):
    """Runs command; on failure passes its message and exit code on."""
    result = subprocess.run(command, capture_output=True, text=True)
    if result.returncode != 0:
        sys.stderr.write(result.stderr)
        sys.exit(result.returncode)
    return result.stdout


def main():
    game = sys.argv[-1]
    with tempfile.TemporaryDirectory() as folder:
        expanded = os.path.join(folder, "expanded.dot")
        step([os.environ["GGG_EXPAND"], game, "-o", expanded])
        solution = json.loads(step([os.environ["GGG_EXPLICIT_SOLVER"], "-f", "json", expanded]))["solution"]
    if "init" not in solution.get("winning_regions", {}):
        sys.stderr.write("expanded_solver.py: no winner for vertex init in the explicit solver's output\n")
        return 1
    print(json.dumps({"solution": {"initial_winner": solution["winning_regions"]["init"]}}))
    return 0


if __name__ == "__main__":
    sys.exit(main())
