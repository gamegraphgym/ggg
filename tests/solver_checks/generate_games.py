#!/usr/bin/env python3
"""Usage: generate_games.py <output dir> <generator> [generator arguments...]

Replace <output dir> by the games the GGG generator produces with the given arguments.
Pass a fixed --seed so that the games, and the known-failures lists naming them, are reproducible.
"""

import shutil
import subprocess
import sys
from pathlib import Path

out_dir, generator, *args = sys.argv[1:]
shutil.rmtree(out_dir, ignore_errors=True)
Path(out_dir).mkdir(parents=True)
sys.exit(subprocess.run([generator, "-o", out_dir, *args], stdout=subprocess.DEVNULL).returncode)
