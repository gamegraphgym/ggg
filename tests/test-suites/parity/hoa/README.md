# Extended-HOA Parity Game Test Suite

Six small parity games from the SYNTCOMP benchmark collection
(https://github.com/SYNTCOMP/benchmarks, commit 3081a8f, directory
`parity/tlsf_based/`), copied unchanged:

| File | Acceptance | Status |
|------|------------|--------|
| `Button.tlsf.ehoa` | transitions | realizable |
| `OneCounterInRange.tlsf.ehoa` | transitions | unrealizable |
| `TorcsAccelerating.tlsf.ehoa` | states | realizable |
| `UnderapproxDemo2.tlsf.ehoa` | transitions | unrealizable |
| `lilydemo01.tlsf.ehoa` | states | unrealizable |
| `lilydemo07.tlsf.ehoa` | states | realizable |

The status is the `STATUS` line of the TLSF specification each game was
translated from (`tlsf/tsl_paper/` and `tlsf/lily/` in the same repository),
and agrees with an explicit expansion of the game solved by the reference
Zielonka of `tests/solver_checks/check_solvers.py`. `status.csv` lists it for
`tests/solver_checks/check_hoa.py`. Statuses for further games must come from
such an explicit solve: the TLSF `STATUS` is not reliable ground truth for the
`.ehoa` files (13 games of `parity/tlsf_based/`, e.g. `KitchenTimerV5`-`V10`,
`SensorSubmodulChooser`, `lilydemo03`-`06`, `15`, `16`, contradict their TLSF).

The SYNTCOMP benchmarks are licensed under the Creative Commons Attribution
4.0 International License (CC BY 4.0, https://creativecommons.org/licenses/by/4.0/).
The Lily demos are from the Lily synthesis tool (Jobstmann and Bloem); the
other games from the TSL benchmarks.
