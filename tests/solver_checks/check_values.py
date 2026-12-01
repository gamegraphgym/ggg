#!/usr/bin/env python3
"""Black-box checks of the values and winning regions of one solver executable on quantitative games.

Complements check_solvers.py, whose 'agree' mode only compares solvers with each other. Two modes:

  discounted  Stochastic discounted games. Player 0 maximises, player 1 minimises, vertices with player -1 are
              probabilistic. Taking an edge (weight w, discount d) from a player vertex to u is worth w + d * X(u),
              where X(u) is the value of u or, if u is probabilistic, the expectation of X over its successors.
              The checker computes the values X of the game in which each player follows the strategy the solver
              reports, or plays optimally if the solver reports none for that player (a strategy for only some
              vertices of a player is an error). This is the fixed point of a contraction, found by iteration.
              The reported values must equal X, which also shows that reported strategies achieve the values, and
              the winning regions must be the signs of X, at probabilistic vertices too: player 1 wins where X is below
              -SIGN_TOLERANCE, player 0 where it is at least -ZERO_TOLERANCE (so at ties), and neither is required
              in between, where the value solver's accuracy (1e-7) can tip the sign. Probabilistic vertices
              must have no strategy entry.
  mean-payoff Mean-payoff games with weights on vertices. The mean-payoff value of every vertex is computed by
              enumerating all positional strategy pairs (max over player 0 of min over player 1; the game is
              positionally determined). The solvers report winning regions, not values, so the regions are
              compared: player 0 must win where the value is positive and player 1 elsewhere, including at
              value exactly 0 (docs/games.md). A game with more than --max-strategies
              strategy pairs fails ("too large to verify").

Results are per game and reported as in check_solvers.py (see its docstring for --known-failures).
Exit codes: 0 = check passed, 1 = check failed, 2 = harness error.
"""

import argparse
import sys
from fractions import Fraction
from itertools import product
from math import prod

from check_common import add_common_arguments, by_index, collect_games, parse_game, report, run_main, run_solver

MAX_SWEEPS = 100_000  # iterations before a fixed-point computation counts as not converged
CONVERGED = 1e-12  # largest change in a sweep at which it counts as converged
# Winners are checked for games whose values stay below 1e6 and are not within 1e-10 of 0 on the negative side
# (the solvers count -1e-12 times the largest value as 0, the value solver -1e-7 more).
ZERO_TOLERANCE = 1e-10  # a value above minus this is 0 or more, up to the checker's own rounding
SIGN_TOLERANCE = 1e-6  # a value below minus this is negative, also for the least accurate solver (1e-7)


def discounted_values(player, out, moves):
    """Values of the stochastic discounted game when each vertex in `moves` ({vertex: successor}) follows its move
    and every other player vertex plays optimally; None if the iteration does not converge.

    `out[v]` lists (successor, weight, discount, probability) for the edges of v.
    """
    x = [0.0] * len(player)
    for _ in range(MAX_SWEEPS):
        change = 0.0
        for v, edges in enumerate(out):
            if player[v] == -1:
                new = sum(p * x[t] for t, _, _, p in edges)
            elif v in moves:
                new = next(w + d * x[t] for t, w, d, _ in edges if t == moves[v])
            else:
                new = (max if player[v] == 0 else min)(w + d * x[t] for t, w, d, _ in edges)
            change, x[v] = max(change, abs(new - x[v])), new
        if change < CONVERGED:
            return x
    return None


def check_discounted(args, games):
    """Return {game file name: [problems]} for the games that fail."""
    failures = {}
    for game in games:
        names, attrs, edges = parse_game(game)
        n = len(names)
        player = [int(a["player"]) for a in attrs]
        out = [[] for _ in range(n)]
        for src, dst, a in edges:
            weight, discount, probability = (float(a.get(k, 0)) for k in ("weight", "discount", "probability"))
            out[src].append((dst, weight, discount, probability))
        index = {name: i for i, name in enumerate(names)}
        problems = failures.setdefault(game.name, [])
        solution, error = run_solver(args.solver, game, args.timeout)
        if error:
            problems.append(error)
            continue
        try:
            values = by_index(solution["values"], index)
            regions = by_index(solution["winning_regions"], index)
            reported = by_index(solution.get("strategy", {}), index)
            strategy = {v: index[t] for v, t in reported.items() if t is not None}
        except KeyError as exc:
            problems.append(f"output has no values or names an unknown vertex ({exc})")
            continue
        if any(v not in values for v in range(n)):
            problems.append("values missing for some vertices")
            continue
        chance_moves = [v for v in strategy if player[v] == -1]
        if chance_moves:
            problems.append(f"strategy entry for probabilistic vertex {names[chance_moves[0]]}")
        for p in (0, 1):
            owned = [v for v in range(n) if player[v] == p]
            given = [v for v in owned if v in strategy]
            if given and len(given) < len(owned):
                missing = next(v for v in owned if v not in strategy)
                problems.append(f"strategy of player {p} is incomplete (no move for {names[missing]})")
            for v in given:
                if strategy[v] not in [t for t, _, _, _ in out[v]]:
                    problems.append(f"{names[v]}: strategy move to {names[strategy[v]]} is not an edge")
        if problems:
            continue
        # The optimal values, and the values of the reported strategies; both must match the
        # reported values. Together they prove the values correct and the strategies optimal.
        optimal = discounted_values(player, out, {})
        x = discounted_values(player, out, strategy)
        if optimal is None or x is None:
            problems.append(f"value iteration did not converge in {MAX_SWEEPS} sweeps")
            continue
        for label, target in (("wrong values", optimal), ("values not achieved by the strategies", x)):
            # plus a relative part for large values, whose rounding grows with them
            wrong = [v for v in range(n)
                     if abs(float(values[v]) - target[v]) > args.tolerance + 1e-9 * abs(target[v])]
            if wrong:
                v = wrong[0]
                problems.append(f"{len(wrong)} {label} (e.g. {names[v]}: reported {float(values[v]):.6f}, "
                                f"expected {target[v]:.6f})")
        wrong = [v for v in range(n) if (x[v] >= -ZERO_TOLERANCE and regions.get(v) != 0)
                 or (x[v] < -SIGN_TOLERANCE and regions.get(v) != 1)]
        if wrong:
            problems.append(f"winning region disagrees with the sign of the value at {names[wrong[0]]}")
    return {game: problems for game, problems in failures.items() if problems}


def mean_payoff_values(owner, weight, succ):
    """Exact mean-payoff value of every vertex (as Fractions), by enumerating positional strategy pairs.

    A pair of strategies gives a lasso from every vertex; its value is the mean weight on its cycle.
    """
    n = len(owner)
    mine = [v for v in range(n) if owner[v] == 0]
    theirs = [v for v in range(n) if owner[v] == 1]
    best = [None] * n
    move = [None] * n
    for choice0 in product(*(succ[v] for v in mine)):
        for v, t in zip(mine, choice0):
            move[v] = t
        worst = [None] * n
        for choice1 in product(*(succ[v] for v in theirs)):
            for v, t in zip(theirs, choice1):
                move[v] = t
            cycle_mean = [None] * n
            for start in range(n):
                path, v = [], start
                while cycle_mean[v] is None and v not in path:
                    path.append(v)
                    v = move[v]
                if cycle_mean[v] is None:  # a new cycle: the path from v on
                    cycle = path[path.index(v):]
                    cycle_mean[v] = Fraction(sum(weight[c] for c in cycle), len(cycle))
                for u in path:
                    cycle_mean[u] = cycle_mean[v]
            worst = [m if w is None or m < w else w for m, w in zip(cycle_mean, worst)]
        best = [w if b is None or w > b else b for w, b in zip(worst, best)]
    return best


def check_mean_payoff(args, games):
    """Return {game file name: [problems]} for the games that fail."""
    failures = {}
    for game in games:
        names, attrs, edges = parse_game(game)
        owner = [int(a["player"]) for a in attrs]
        weight = [int(a["weight"]) for a in attrs]
        succ = [[] for _ in names]
        for src, dst, _ in edges:
            succ[src].append(dst)
        problems = failures.setdefault(game.name, [])
        if any(not s for s in succ):
            problems.append("game has vertices without successors; the checker cannot judge it")
            continue
        pairs = prod(len(s) for s in succ)
        if pairs > args.max_strategies:
            problems.append(f"too large to verify ({pairs} strategy pairs, limit {args.max_strategies})")
            continue
        solution, error = run_solver(args.solver, game, args.timeout)
        if error:
            problems.append(error)
            continue
        values = mean_payoff_values(owner, weight, succ)
        index = {name: i for i, name in enumerate(names)}
        try:
            regions = by_index(solution["winning_regions"], index)
        except KeyError as exc:
            problems.append(f"output names an unknown vertex {exc}")
            continue
        wrong = [v for v in range(len(names)) if regions.get(v) != (0 if values[v] > 0 else 1)]
        if wrong:
            v = wrong[0]
            problems.append(f"{len(wrong)}/{len(names)} vertices assigned the wrong winner "
                            f"(e.g. {names[v]}: value {values[v]}, solver says player {regions.get(v)})")
    return {game: problems for game, problems in failures.items() if problems}


def main():
    parser = argparse.ArgumentParser(description=__doc__, formatter_class=argparse.RawDescriptionHelpFormatter)
    parser.add_argument("mode", choices=["discounted", "mean-payoff"])
    add_common_arguments(parser)
    parser.add_argument("--solver", required=True, help="solver executable")
    # Values are printed with 6 decimals, so they are off by up to 5e-7 even when correct.
    parser.add_argument("--tolerance", type=float, default=1e-5,
                        help="discounted mode: max difference between a reported and the true value, "
                             "plus 1e-9 relative")
    parser.add_argument("--max-strategies", type=int, default=20_000,
                        help="mean-payoff mode: most positional strategy pairs to enumerate per game")
    args = parser.parse_args()

    games = collect_games(args)
    if games is None:
        return 2
    check = check_discounted if args.mode == "discounted" else check_mean_payoff
    return report(args, games, check(args, games))


if __name__ == "__main__":
    run_main(main)
