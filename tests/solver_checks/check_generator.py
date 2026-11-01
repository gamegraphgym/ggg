#!/usr/bin/env python3
"""Usage: check_generator.py <generator> <work dir> [invalid arguments...]

Each invalid argument is one parameter set, split at spaces; the generator must reject it
with an error exit code, not a crash. Also checks that a fixed --seed reproduces the games,
and that the seed printed by a run without --seed reproduces that run.
"""

import re
import shutil
import subprocess
import sys
from pathlib import Path

generator, work_dir, *invalid = sys.argv[1:]
work = Path(work_dir)
shutil.rmtree(work, ignore_errors=True)
failures = []


def run(name, *args):
    out = work / name
    proc = subprocess.run([generator, "-o", str(out), *args], capture_output=True, text=True)
    games = {p.name: p.read_bytes() for p in sorted(out.glob("*.dot"))} if out.is_dir() else {}
    return proc, games


for i, args in enumerate(invalid):
    proc, _ = run(f"invalid{i}", *args.split())
    # A negative return code is a signal; shells report it as 128 + signal.
    if not 0 < proc.returncode < 128:
        failures.append(f"'{args}': exit code {proc.returncode}, expected an error")

_, first = run("seed_a", "-c", "3", "--seed", "42")
_, second = run("seed_b", "-c", "3", "--seed", "42")
if not first or first != second:
    failures.append("--seed 42 gives different games")

proc, seedless = run("seedless", "-c", "3")
match = re.search(r"^Seed: (\d+)$", proc.stdout, re.M)
if not match:
    failures.append("no seed printed")
elif run("reseeded", "-c", "3", "--seed", match.group(1))[1] != seedless:
    failures.append(f"printed seed {match.group(1)} does not reproduce the games")

print("\n".join(failures) or "OK")
sys.exit(1 if failures else 0)
