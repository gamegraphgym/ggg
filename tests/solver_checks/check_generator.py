#!/usr/bin/env python3
"""Usage: check_generator.py <generator> <work dir> [invalid arguments...]

Each invalid argument is one parameter set, split at spaces; the generator must reject it
with an error exit code, not a crash.
"""

import shutil
import subprocess
import sys
from pathlib import Path

generator, work_dir, *invalid = sys.argv[1:]
work = Path(work_dir)
shutil.rmtree(work, ignore_errors=True)
failures = []


def run(name, *args):
    return subprocess.run([generator, "-o", str(work / name), *args], capture_output=True, text=True)


for i, args in enumerate(invalid):
    proc = run(f"invalid{i}", *args.split())
    # A negative return code is a signal; shells report it as 128 + signal.
    if not 0 < proc.returncode < 128:
        failures.append(f"'{args}': exit code {proc.returncode}, expected an error")

print("\n".join(failures) or "OK")
sys.exit(1 if failures else 0)
