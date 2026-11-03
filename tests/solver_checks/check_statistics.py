#!/usr/bin/env python3
"""Check that a solver reports its statistics in both output formats.

Usage: check_statistics.py <solver> <game> <statistic>...

The JSON output must have a "statistics" object holding exactly the listed
statistics, and the plain output a "Statistics:" line naming each of them.
"""

import json
import subprocess
import sys


def run(solver, game, *args):
    proc = subprocess.run([solver, *args, game], capture_output=True, text=True, timeout=60)
    if proc.returncode != 0:
        sys.exit(f"{solver} exited with {proc.returncode}: {proc.stderr.strip()}")
    return proc.stdout


def main():
    if len(sys.argv) < 4:
        sys.exit(__doc__)
    solver, game, expected = sys.argv[1], sys.argv[2], sorted(sys.argv[3:])

    statistics = json.loads(run(solver, game, "-f", "json")).get("statistics")
    if not isinstance(statistics, dict):
        sys.exit("JSON output has no \"statistics\" object")
    if sorted(statistics) != expected:
        sys.exit(f"JSON statistics are {sorted(statistics)}, expected {expected}")

    lines = [line for line in run(solver, game).splitlines() if line.startswith("Statistics: ")]
    if len(lines) != 1:
        sys.exit("plain output has no single \"Statistics:\" line")
    missing = [name for name in expected if f"{name}:" not in lines[0]]
    if missing:
        sys.exit(f"plain statistics miss {missing}: {lines[0]}")

    print(f"{len(expected)} statistics: {json.dumps(statistics)}")


if __name__ == "__main__":
    main()
