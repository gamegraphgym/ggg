#!/usr/bin/env python3
"""Check that a solver binary rejects bad command lines with exit code 2.

Usage: check_cli.py <solver> <game>
"""

import subprocess
import sys

solver, game = sys.argv[1:]
cases = [
    (["--fromat", "json", game], 2),  # misspelled option: was taken as the input file
    ([game, "--bogus"], 2),  # unknown option: was ignored
    (["-f", "xml", game], 2),  # unknown format: was printed as plain
    ([game, game], 2),  # second input: was ignored
    ([], 2),  # no input
    (["-f", "json", game], 0),
    (["-vv", "-"], 0),  # verbosity, input from stdin
]
failures = 0
for args, expected in cases:
    with open(game) as stdin:
        code = subprocess.run([solver, *args], stdin=stdin, capture_output=True).returncode
    if code != expected:
        print(f"{' '.join(args)!r}: exit {code}, expected {expected}")
        failures += 1
sys.exit(1 if failures else 0)
