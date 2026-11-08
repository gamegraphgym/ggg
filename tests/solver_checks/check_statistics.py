#!/usr/bin/env python3
"""Check that a solver reports its statistics in both output formats.

Usage: check_statistics.py <solver> <game> <statistic>...

The JSON output must have a "statistics" object holding exactly the listed
statistics, and the plain output a line "Statistics:" followed by one line
"  name: value" for each of them; the same with --statistics-only, which must
leave out the solution.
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

    for options in ([], ["--statistics-only"]):
        output = json.loads(run(solver, game, "-f", "json", *options))
        statistics = output.get("statistics")
        if not isinstance(statistics, dict):
            sys.exit(f"JSON output {options} has no \"statistics\" object")
        if sorted(statistics) != expected:
            sys.exit(f"JSON statistics {options} are {sorted(statistics)}, expected {expected}")
        if ("solution" in output) == bool(options):
            sys.exit(f"JSON output {options}: the solution is {'there' if options else 'missing'}")

        lines = run(solver, game, *options).splitlines()
        if lines.count("Statistics:") != 1:
            sys.exit(f"plain output {options} has no single \"Statistics:\" line")
        block = []
        for line in lines[lines.index("Statistics:") + 1:]:
            if not line.startswith("  "):
                break
            block.append(line)
        names = sorted(line.split(":")[0].strip() for line in block)
        if names != expected:
            sys.exit(f"plain statistics {options} are {names}, expected {expected}")
        if options:
            if any(line.startswith(("Initial winner", "Winning regions", "Strategy", "Values")) for line in lines):
                sys.exit("plain output --statistics-only has the solution")
            if [line.split(":")[0] for line in lines[:4]] != ["Time to solve", "Time to parse", "Time to prepare", "Total time"]:
                sys.exit("plain output --statistics-only does not start with the four times")

    print(f"{len(expected)} statistics: {json.dumps(statistics)}")


if __name__ == "__main__":
    main()
