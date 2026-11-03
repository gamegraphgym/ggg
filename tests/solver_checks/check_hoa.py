#!/usr/bin/env python3
"""Check a parity solver on extended-HOA parity games (SYNTCOMP parity track).

Usage:
  check_hoa.py <solver> --suite <folder>
      Every .ehoa file listed in <folder>/status.csv (file,status) must get the initial winner its status gives:
      0 if realizable (the controller wins), 1 if unrealizable.
  check_hoa.py <solver> --random <count> --seed <seed> --dir <folder>
      Writes <count> random small games to <folder> (deterministic, complete, of every parity variant, state- and
      transition-based acceptance, unmarked and multi-marked edges, aliases) and compares the solver's initial winner
      with this script's own: the game expanded explicitly (environment vertex per state, controller vertex per
      uncontrollable letter, one vertex per full letter carrying the edge's priority) and solved by the reference
      Zielonka of check_solvers.py, with the priorities derived by evaluating the Acceptance formula on each set.
"""

import argparse
import csv
import itertools
import json
import os
import random
import subprocess
import sys

from check_solvers import zielonka


def run(solver, path):
    result = subprocess.run([solver, "-f", "json", path], capture_output=True, text=True, timeout=600)
    if result.returncode != 0:
        return f"exit {result.returncode}: {result.stderr.strip()}"
    return json.loads(result.stdout)["solution"]["initial_winner"]


def check_suite(solver, folder):
    with open(os.path.join(folder, "status.csv")) as f:
        rows = list(csv.DictReader(f))
    failures = 0
    for row in rows:
        expected = {"realizable": 0, "unrealizable": 1}[row["status"]]
        winner = run(solver, os.path.join(folder, row["file"]))
        if winner != expected:
            print(f"{row['file']}: initial winner {winner}, expected {expected} ({row['status']})")
            failures += 1
    print(f"{len(rows) - failures} of {len(rows)} games pass")
    return failures == 0 and len(rows) > 0


# ----------------------------------------------------------------- random games
# A formula is ("t",), ("f",), ("ap", i), ("not", g), ("and", g, h), ("or", g, h) or ("alias", name).


def random_formula(rng, num_aps, depth):
    if depth == 0 or rng.random() < 0.3:
        return ("ap", rng.randrange(num_aps)) if rng.random() < 0.9 else (rng.choice(["t", "f"]),)
    op = rng.choice(["not", "and", "or"])
    if op == "not":
        return ("not", random_formula(rng, num_aps, depth - 1))
    return (op, random_formula(rng, num_aps, depth - 1), random_formula(rng, num_aps, depth - 1))


def text(g):
    if g[0] in ("t", "f"):
        return g[0]
    if g[0] == "ap":
        return str(g[1])
    if g[0] == "alias":
        return g[1]
    if g[0] == "not":
        return f"!{text(g[1])}"
    return f"({text(g[1])} {'&' if g[0] == 'and' else '|'} {text(g[2])})"


def holds(g, letter, aliases):
    kind = g[0]
    if kind in ("t", "f"):
        return kind == "t"
    if kind == "ap":
        return letter[g[1]]
    if kind == "alias":
        return holds(aliases[g[1]], letter, aliases)
    if kind == "not":
        return not holds(g[1], letter, aliases)
    left, right = holds(g[1], letter, aliases), holds(g[2], letter, aliases)
    return left and right if kind == "and" else left or right


def acceptance(k, is_max, even):
    """HOA's canonical formula for parity max|min even|odd k."""
    if k == 0:
        return "f" if even else "t"
    order = list(range(k - 1, -1, -1)) if is_max else list(range(k))
    good = lambda c: (c % 2 == 0) == even
    formula = ("Inf" if good(order[-1]) else "Fin") + f"({order[-1]})"
    for i, c in enumerate(reversed(order[:-1])):
        inner = formula if i == 0 else f"({formula})"
        formula = f"Inf({c}) | {inner}" if good(c) else f"Fin({c}) & {inner}"
    return formula


def accepts(formula, seen):
    """Evaluate an Acceptance formula on the set of acceptance sets seen infinitely often."""
    expr = formula.replace("|", " or ").replace("&", " and ").replace("!", " not ")
    expr = expr.replace("Inf(", "(lambda c: c in seen)(").replace("Fin(", "(lambda c: c not in seen)(")
    expr = " ".join({"t": "True", "f": "False"}.get(token, token) for token in expr.split())
    return eval(expr, {"seen": seen})


def random_game(rng):
    num_aps = rng.randint(1, 3)
    controllable = sorted(rng.sample(range(num_aps), rng.randint(0, num_aps)))
    n, k = rng.randint(1, 5), rng.randint(1, 4)
    is_max, even, state_based = rng.random() < 0.5, rng.random() < 0.5, rng.random() < 0.3
    aliases = {}
    if rng.random() < 0.3:
        aliases["@a"] = random_formula(rng, num_aps, 2)
    states = []
    for _ in range(n):
        # Deterministic and complete: edge i reads ¬g_1 ∧ ... ∧ ¬g_{i-1} ∧ g_i, the last edge ¬g_1 ∧ ... ∧ ¬g_{e-1}.
        guards = [random_formula(rng, num_aps, 2) if rng.random() < 0.8 or not aliases else ("alias", "@a")
                  for _ in range(rng.randint(0, 2))]
        edges, rest = [], None
        for g in guards + [None]:
            label = g if rest is None else (rest if g is None else ("and", rest, g))
            label = ("t",) if label is None else label
            marks = [] if state_based or rng.random() < 0.15 else rng.sample(range(k), min(k, 1 if rng.random() < 0.8 else 2))
            edges.append((label, rng.randrange(n), marks))
            if g is not None:
                rest = ("not", g) if rest is None else ("and", rest, ("not", g))
        states.append((rng.sample(range(k), 1) if state_based else [], edges))
    return num_aps, controllable, n, k, is_max, even, aliases, states


def write_hoa(path, game, rng):
    num_aps, controllable, n, k, is_max, even, aliases, states = game
    lines = ["HOA: v1", "/* random test game */", f"States: {n}", "Start: 0",
             f"acc-name: parity {'max' if is_max else 'min'} {'even' if even else 'odd'} {k}",
             f"Acceptance: {k} {acceptance(k, is_max, even)}",
             "AP: " + " ".join([str(num_aps)] + [f'"p{i}"' for i in range(num_aps)]),
             "controllable-AP: " + " ".join(map(str, controllable))]
    lines += [f"Alias: {name} {text(g)}" for name, g in aliases.items()]
    lines += ["properties: deterministic complete", "--BODY--"]
    for s, (state_marks, edges) in enumerate(states):
        name = f' "q{s}"' if rng.random() < 0.5 else ""
        marks = " {" + " ".join(map(str, state_marks)) + "}" if state_marks else ""
        lines.append(f"State: {s}{name}{marks}")
        for label, target, marks in edges:
            lines.append(f"[{text(label)}] {target}" + (" {" + " ".join(map(str, marks)) + "}" if marks else ""))
    lines.append("--END--")
    with open(path, "w") as f:
        f.write("\n".join(lines) + "\n")


def expected_winner(game):
    num_aps, controllable, n, k, is_max, even, aliases, states = game
    formula = acceptance(k, is_max, even)
    # Priorities of the deciding set of an edge (None: no mark), from least to most significant, each the
    # smallest number above the previous one with the parity of the Acceptance formula's verdict on that set.
    significance = [None] + (list(range(k)) if is_max else list(range(k - 1, -1, -1)))
    priority, last = {}, 0
    for c in significance:
        wanted = 0 if accepts(formula, set() if c is None else {c}) else 1
        last = last + 1 if (last + 1) % 2 == wanted else last + 2
        priority[c] = last
    deciding = lambda marks: max(marks, key=significance.index) if marks else None

    uncontrollable = [a for a in range(num_aps) if a not in controllable]
    owner, prio, succ = [], [], []

    def vertex(player, p):
        owner.append(player)
        prio.append(p)
        succ.append([])
        return len(owner) - 1

    env = [vertex(1, 0) for _ in range(n)]
    for s, (state_marks, edges) in enumerate(states):
        for u in itertools.product([False, True], repeat=len(uncontrollable)):
            ctrl = vertex(0, 0)
            succ[env[s]].append(ctrl)
            for c in itertools.product([False, True], repeat=len(controllable)):
                letter = [False] * num_aps
                for a, value in zip(uncontrollable, u):
                    letter[a] = value
                for a, value in zip(controllable, c):
                    letter[a] = value
                (_, target, marks), = [e for e in edges if holds(e[0], letter, aliases)]
                step = vertex(0, priority[deciding(marks + state_marks)])
                succ[ctrl].append(step)
                succ[step].append(env[target])
    pred = [[] for _ in owner]
    for v, ws in enumerate(succ):
        for w in ws:
            pred[w].append(v)
    won = zielonka(set(range(len(owner))), succ, pred, owner, prio)
    return 0 if env[0] in won[0] else 1


def check_random(solver, count, seed, folder):
    os.makedirs(folder, exist_ok=True)
    rng = random.Random(seed)
    failures, wins = 0, [0, 0]
    for i in range(count):
        game = random_game(rng)
        path = os.path.join(folder, f"random_{i:03}.ehoa")
        write_hoa(path, game, rng)
        expected, winner = expected_winner(game), run(solver, path)
        wins[expected] += 1
        if winner != expected:
            print(f"{path}: initial winner {winner}, expected {expected}")
            failures += 1
    print(f"{count - failures} of {count} random games agree (controller wins {wins[0]}, environment {wins[1]})")
    return failures == 0


def main():
    parser = argparse.ArgumentParser()
    parser.add_argument("solver")
    parser.add_argument("--suite")
    parser.add_argument("--random", type=int)
    parser.add_argument("--seed", type=int, default=1)
    parser.add_argument("--dir")
    args = parser.parse_args()
    ok = check_suite(args.solver, args.suite) if args.suite else check_random(args.solver, args.random, args.seed, args.dir)
    sys.exit(0 if ok else 1)


if __name__ == "__main__":
    main()
