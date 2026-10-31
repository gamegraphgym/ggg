"""Helpers shared by the solver check scripts (check_solvers.py, check_values.py)."""

import json
import re
import subprocess
import sys
from pathlib import Path

# --------------------------------------------------------------------------- I/O


def strip_comments(text):
    """Remove DOT comments (`//...`, `/*...*/`, and lines starting with `#`) outside quoted strings."""
    out, i, quoted = [], 0, False
    while i < len(text):
        c = text[i]
        if quoted:
            out.append(c)
            if c == "\\" and i + 1 < len(text):
                out.append(text[i + 1])
                i += 1
            elif c == '"':
                quoted = False
        elif c == '"':
            quoted = True
            out.append(c)
        elif text.startswith("//", i) or (c == "#" and (i == 0 or text[i - 1] == "\n")):
            i = text.find("\n", i)
            if i == -1:
                break
            continue
        elif text.startswith("/*", i):
            end = text.find("*/", i + 2)
            i = len(text) if end == -1 else end + 2
            continue
        else:
            out.append(c)
        i += 1
    return "".join(out)


def parse_attrs(text):
    """Parse the inside of a DOT attribute list into a dict of strings."""
    fields = {}
    for key, quoted, bare in re.findall(r'(\w+)\s*=\s*(?:"((?:[^"\\]|\\.)*)"|([^,\]\s]*))', text or ""):
        fields[key] = bare or quoted.replace('\\"', '"')
    return fields


def parse_game(path):
    """Parse the simple DOT subset used by the test suites.

    Returns (names, vertex attributes, edges), indexed by vertex in declaration order;
    an edge is (source, target, attributes). Solvers identify vertices by their `name`
    attribute.
    """
    text = strip_comments(path.read_text())
    nodes = re.findall(r"^\s*(\w+)\s*\[([^\]]*)\]\s*;", text, re.M)
    node_lines = [line for line in text.splitlines() if "[" in line and "->" not in line]
    if len(node_lines) != len(nodes):
        raise ValueError(f"{path.name}: could not parse all vertex declarations")
    index = {node_id: i for i, (node_id, _) in enumerate(nodes)}
    attrs = [parse_attrs(a) for _, a in nodes]
    names = [a.get("name") or node_id for (node_id, _), a in zip(nodes, attrs)]  # unnamed vertices: use the id
    edges = []
    for src, dst, edge_attrs in re.findall(r"^\s*(\w+)\s*->\s*(\w+)\s*(?:\[([^\]]*)\])?", text, re.M):
        if src not in index or dst not in index:
            raise ValueError(f"{path.name}: edge {src} -> {dst} uses an undeclared vertex")
        edges.append((index[src], index[dst], parse_attrs(edge_attrs)))
    if len(set(names)) != len(names):
        raise ValueError(f"{path.name}: vertex names are not unique")
    return names, attrs, edges


def run_solver(binary, game, timeout):
    """Return (solution dict, None) or (None, error message)."""
    try:
        proc = subprocess.run([binary, "-f", "json", str(game)], capture_output=True, text=True, timeout=timeout)
    except subprocess.TimeoutExpired:
        return None, f"timeout after {timeout}s"
    if proc.returncode != 0:
        last_line = proc.stderr.strip().splitlines()[-1:]
        return None, f"exit code {proc.returncode}: {''.join(last_line)}"
    try:
        solution = json.loads(proc.stdout)["solution"]
        solution["winning_regions"]
    except (ValueError, KeyError, TypeError) as exc:
        return None, f"malformed output ({exc!r})"
    return solution, None


def by_index(mapping, index):
    """Translate a {vertex name: value} map to {vertex index: value} using {name: index}."""
    return {index[k]: v for k, v in mapping.items()}


# ------------------------------------------------------------ command line, reporting


def add_common_arguments(parser):
    parser.add_argument("--suite", required=True, type=Path, action="append",
                        help="directory of games (*.dot, *.gv); repeatable")
    parser.add_argument("--timeout", type=float, default=60, help="seconds per solver run")
    parser.add_argument("--known-failures", type=Path, help="file listing games expected to fail")


def collect_games(args):
    """Return the sorted games of all suites, or None (after a message) if there is a problem."""
    # A missing suite directory counts as empty (regression directories exist only once they hold a game).
    games = sorted(p for suite in args.suite if suite.is_dir() for p in suite.iterdir() if p.suffix in (".dot", ".gv"))
    if not games:
        print(f"no games found in {', '.join(map(str, args.suite))}", file=sys.stderr)
        return None
    if len({game.name for game in games}) != len(games):
        print("game file names must be unique across suites", file=sys.stderr)
        return None
    return games


def report(args, games, failures):
    """Compare `failures` ({game file name: [problems]}) with the known failures; return the exit code."""
    known = set()
    if args.known_failures:
        lines = (line.split("#")[0].strip() for line in args.known_failures.read_text().splitlines())
        known = {line for line in lines if line}

    unexpected = sorted(set(failures) - known)
    fixed = sorted(known - set(failures))
    for name in unexpected[:20]:
        print(f"FAIL {name}: {'; '.join(failures[name])}")
    if len(unexpected) > 20:
        print(f"... and {len(unexpected) - 20} more")
    for name in fixed:
        print(f"FIXED {name}: listed as a known failure but passes now; remove it from {args.known_failures}")
    print(f"{len(games)} games: {len(failures)} failing ({len(failures) - len(unexpected)} known), {len(fixed)} fixed")
    return 1 if unexpected or fixed else 0


def run_main(main):
    try:
        sys.exit(main())
    except Exception as exc:  # report harness bugs distinctly from solver failures
        print(f"harness error: {exc!r}", file=sys.stderr)
        sys.exit(2)
