# Regression games

One game per fixed solver bug, in `<game type>/` (`parity`, `buechi`, `mean_payoff`, `stochastic_discounted`).
The solver checks (`ctest -L solver_check`) run every solver of that game type on them, alongside `tests/test-suites/`.

Every pull request that fixes a solver bug adds one:
- the smallest game that shows the bug, named `issue<N>-<short-description>.dot` (use `pr<N>-...` if there is no issue);
- it must fail the checks on `main` and pass with the fix;
- a comment at the top states the expected result, e.g. `// Player 1 wins every vertex; was: v2 won by player 0`.
- if the game also hits a different, still open bug, add it to that check's list in `tests/solver_checks/known_failures/`.

`solver_check.regressions_layout` fails if a file here would not be read (wrong directory name, subdirectory, other extension).

Limitations: for mean-payoff and stochastic discounted games the checks only compare solvers, so a bug that all solvers share can't have a failing game yet; games with dead ends can't pass the parity checks.
