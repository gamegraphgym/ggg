#!/usr/bin/env python3
"""Black-box correctness checks for GGG solver executables.

Runs solver binaries (via their standard CLI, `-f json`) on one or more directories of games
and checks the results. Two modes:

  parity  Compare winning regions with an independent reference implementation
          (Zielonka's recursive algorithm) and verify that the reported
          strategies are winning. Also used for Büchi games, which are parity
          games with priorities {0, 1}.
  agree   Check that several solvers for the same game type return the same
          winning regions and (within a tolerance) the same values.

Results are per game. A game fails if a solver exits non-zero on it (e.g.
rejects it during validation), times out, prints malformed output, or gives a
wrong result. Games with dead ends (vertices without successors) fail in parity
mode, since the checker does not define their semantics.

--known-failures names a file listing games (one file name per line, `#` starts
a comment) that are expected to fail because of known, not yet fixed bugs. The
check then fails on any other failing game, and also on a listed game that now
passes, so that fixed games are removed from the list.

Exit codes: 0 = check passed, 1 = check failed, 2 = harness error,
77 = not applicable (the solver's solution type provides no strategies).
"""

import argparse
import json
import re
import subprocess
import sys
from pathlib import Path

sys.setrecursionlimit(100_000)

SKIPPED = 77  # ctest reports this exit code as "skipped" (SKIP_RETURN_CODE)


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


def parse_dot(path):
    """Parse the simple DOT subset used by the test suites into arrays.

    Returns (names, owner, priority, succ), indexed by vertex in declaration order.
    Solvers identify vertices by their `name` attribute.
    """
    text = strip_comments(path.read_text())
    nodes = re.findall(r"^\s*(\w+)\s*\[([^\]]*)\]\s*;", text, re.M)
    node_lines = [line for line in text.splitlines() if "[" in line and "->" not in line]
    if len(node_lines) != len(nodes):
        raise ValueError(f"{path.name}: could not parse all vertex declarations")
    index = {node_id: i for i, (node_id, _) in enumerate(nodes)}
    names, owner, priority = [], [], []
    for node_id, attrs in nodes:
        fields = {}
        for key, quoted, bare in re.findall(r'(\w+)\s*=\s*(?:"((?:[^"\\]|\\.)*)"|([^,\]\s]*))', attrs):
            fields[key] = bare or quoted.replace('\\"', '"')
        names.append(fields.get("name") or node_id)  # the parser names unnamed vertices by their id
        owner.append(int(fields["player"]))
        priority.append(int(fields["priority"]))
    succ = [[] for _ in nodes]
    for src, dst in re.findall(r"^\s*(\w+)\s*->\s*(\w+)", text, re.M):
        if src not in index or dst not in index:
            raise ValueError(f"{path.name}: edge {src} -> {dst} uses an undeclared vertex")
        succ[index[src]].append(index[dst])
    if len(set(names)) != len(names):
        raise ValueError(f"{path.name}: vertex names are not unique")
    return names, owner, priority, succ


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


# ------------------------------------------------------------ reference solver


def attractor(vertices, succ, pred, owner, target, player):
    attr = set(target)
    escapes = {}
    queue = list(target)
    while queue:
        v = queue.pop()
        for u in pred[v]:
            if u not in vertices or u in attr:
                continue
            if owner[u] != player:
                escapes[u] = escapes.get(u, sum(1 for w in succ[u] if w in vertices)) - 1
                if escapes[u] > 0:
                    continue
            attr.add(u)
            queue.append(u)
    return attr


def zielonka(vertices, succ, pred, owner, priority):
    """Return (W0, W1) for the max-parity game restricted to `vertices`."""
    if not vertices:
        return set(), set()
    top = max(priority[v] for v in vertices)
    p = top % 2
    a = attractor(vertices, succ, pred, owner, {v for v in vertices if priority[v] == top}, p)
    sub = zielonka(vertices - a, succ, pred, owner, priority)
    if not sub[1 - p]:
        won = [set(), set()]
        won[p] = set(vertices)
        return tuple(won)
    b = attractor(vertices, succ, pred, owner, sub[1 - p], 1 - p)
    sub = zielonka(vertices - b, succ, pred, owner, priority)
    won = [set(), set()]
    won[p] = sub[p]
    won[1 - p] = sub[1 - p] | b
    return tuple(won)


# --------------------------------------------------------- strategy verifier


def sccs(vertices, edges):
    """Tarjan's algorithm (iterative); returns a list of SCCs."""
    index, low, on_stack, stack, result = {}, {}, set(), [], []
    counter = 0
    for root in vertices:
        if root in index:
            continue
        work = [(root, iter(edges(root)))]
        index[root] = low[root] = counter
        counter += 1
        stack.append(root)
        on_stack.add(root)
        while work:
            v, it = work[-1]
            advanced = False
            for w in it:
                if w not in index:
                    index[w] = low[w] = counter
                    counter += 1
                    stack.append(w)
                    on_stack.add(w)
                    work.append((w, iter(edges(w))))
                    advanced = True
                    break
                if w in on_stack:
                    low[v] = min(low[v], index[w])
            if advanced:
                continue
            work.pop()
            if work:
                low[work[-1][0]] = min(low[work[-1][0]], low[v])
            if low[v] == index[v]:
                comp = []
                while True:
                    w = stack.pop()
                    on_stack.discard(w)
                    comp.append(w)
                    if w == v:
                        break
                result.append(comp)
    return result


def verify_strategy(names, owner, priority, succ, region, strategy, player):
    """Check that `strategy` wins for `player` from every vertex in `region`.

    Returns None if it does, else a description of the first problem found.
    """
    for v in sorted(region):
        if owner[v] == player:
            t = strategy.get(v)
            if t is None:
                return f"{names[v]}: no strategy given"
            if t not in succ[v]:
                return f"{names[v]}: strategy move to {names[t]} is not an edge"
            if t not in region:
                return f"{names[v]}: strategy leaves the winning region"
        elif any(t not in region for t in succ[v]):
            return f"{names[v]}: opponent can leave the winning region"

    def moves(v):
        return [strategy[v]] if owner[v] == player else succ[v]

    # With the strategy fixed, the opponent wins iff it can reach a cycle whose
    # maximal priority has the opponent's parity.
    for d in sorted({priority[v] for v in region if priority[v] % 2 != player}):
        sub = {v for v in region if priority[v] <= d}
        for comp in sccs(sorted(sub), lambda v: [w for w in moves(v) if w in sub]):
            is_cycle = len(comp) > 1 or comp[0] in moves(comp[0])
            if is_cycle and any(priority[v] == d for v in comp):
                return f"opponent can force a cycle with maximal priority {d} (through {names[comp[0]]})"
    return None


# ------------------------------------------------------------------- checks


def check_parity(args, games):
    """Return {game file name: [problems]} for the games that fail.

    Return None for the strategies aspect if the solver's solution type provides
    no strategies (its output has no "strategy" member on any game).
    """
    failures = {}
    solved = 0  # games the solver ran on without error
    without_strategies = []  # games whose output has no "strategy" member
    for game in games:
        names, owner, priority, succ = parse_dot(game)
        n = len(owner)
        problems = failures.setdefault(game.name, [])
        if any(not s for s in succ):
            problems.append("game has vertices without successors; the checker cannot judge it")
            continue
        solution, error = run_solver(args.solver[0], game, args.timeout)
        if error:
            problems.append(error)
            continue
        solved += 1
        index = {name: i for i, name in enumerate(names)}
        try:
            regions = by_index(solution["winning_regions"], index)
        except KeyError as exc:
            problems.append(f"output names an unknown vertex {exc}")
            continue
        if args.aspect == "regions":
            pred = [[] for _ in range(n)]
            for v in range(n):
                for w in succ[v]:
                    pred[w].append(v)
            w0, w1 = zielonka(set(range(n)), succ, pred, owner, priority)
            expected = {v: 0 for v in w0} | {v: 1 for v in w1}
            wrong = [v for v in range(n) if regions.get(v) != expected[v]]
            if wrong:
                problems.append(f"{len(wrong)}/{n} vertices assigned the wrong winner (e.g. {names[wrong[0]]})")
        else:
            if "strategy" not in solution:
                without_strategies.append(game.name)
                continue
            moves = {k: v for k, v in solution["strategy"].items() if v is not None}
            try:
                strategy = {k: index[v] for k, v in by_index(moves, index).items()}
            except KeyError as exc:
                problems.append(f"strategy names an unknown vertex {exc}")
                continue
            for player in (0, 1):
                region = {v for v, w in regions.items() if w == player}
                problem = verify_strategy(names, owner, priority, succ, region, strategy, player)
                if problem:
                    problems.append(f"player {player} strategy is not winning: {problem}")
    failures = {game: problems for game, problems in failures.items() if problems}
    if without_strategies and len(without_strategies) == solved:
        return None  # the solution type gives no strategies; crashes and dead ends fail the regions check
    for game in without_strategies:
        failures[game] = ["output has no strategy, but the solver gives strategies for other games"]
    return failures


def check_agree(args, games):
    """Return {game file name: [problems]} for the games that fail."""
    failures = {}
    for game in games:
        problems = failures.setdefault(game.name, [])
        results = {}
        for binary in args.solver:
            solution, error = run_solver(binary, game, args.timeout)
            if error:
                problems.append(f"{Path(binary).name}: {error}")
            else:
                results[Path(binary).name] = solution
        if len(results) < 2:
            continue
        (ref_name, ref), *others = results.items()
        for name, sol in others:
            if sol["winning_regions"] != ref["winning_regions"]:
                problems.append(f"winning regions of {name} differ from {ref_name}")
            ref_values, values = ref.get("values"), sol.get("values")
            if ref_values is not None and values is not None:
                bad = [
                    k
                    for k in ref_values
                    if k not in values or abs(float(values[k]) - float(ref_values[k])) > args.tolerance
                ]
                if bad:
                    problems.append(f"values of {name} differ from {ref_name} (e.g. vertex {bad[0]})")
    return {game: problems for game, problems in failures.items() if problems}


def main():
    parser = argparse.ArgumentParser(description=__doc__, formatter_class=argparse.RawDescriptionHelpFormatter)
    parser.add_argument("mode", choices=["parity", "agree"])
    parser.add_argument("--suite", required=True, type=Path, action="append", help="directory of games (*.dot, *.gv); repeatable")
    parser.add_argument("--solver", required=True, action="append", help="solver executable (repeat for 'agree')")
    parser.add_argument("--aspect", choices=["regions", "strategies"], default="regions", help="parity mode only")
    # Solvers print values with 6 decimals, so allow a difference of a few units in the last place.
    parser.add_argument("--tolerance", type=float, default=1e-5, help="agree mode: max difference between values")
    parser.add_argument("--timeout", type=float, default=60, help="seconds per solver run")
    parser.add_argument("--known-failures", type=Path, help="file listing games expected to fail")
    args = parser.parse_args()

    # A missing suite directory counts as empty (regression directories exist only once they hold a game).
    games = sorted(p for suite in args.suite if suite.is_dir() for p in suite.iterdir() if p.suffix in (".dot", ".gv"))
    if not games:
        print(f"no games found in {', '.join(map(str, args.suite))}", file=sys.stderr)
        return 2
    if len({game.name for game in games}) != len(games):
        print("game file names must be unique across suites", file=sys.stderr)
        return 2
    if args.mode == "agree" and len(args.solver) < 2:
        print("'agree' needs at least two --solver arguments", file=sys.stderr)
        return 2

    failures = check_parity(args, games) if args.mode == "parity" else check_agree(args, games)
    if failures is None:
        print("The solver's solution type provides no strategies; nothing to check.")
        if args.known_failures:
            print(f"Note: {args.known_failures} is no longer used by this check.")
        return SKIPPED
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


if __name__ == "__main__":
    try:
        sys.exit(main())
    except Exception as exc:  # report harness bugs distinctly from solver failures
        print(f"harness error: {exc!r}", file=sys.stderr)
        sys.exit(2)
