# AIGER Safety Game Test Suite

Six small safety games from the SYNTCOMP benchmark collection
(https://github.com/SYNTCOMP/benchmarks, commit 3081a8f, directory `aiger/`),
copied unchanged:

| File | Origin | Status |
|------|--------|--------|
| `cnt2n.aag` | `toy_examples/` | realizable |
| `demo-v13_2_REAL.aag` | `LTL2AIG/` | realizable |
| `demo-v2_2_UNREAL.aag` | `LTL2AIG/` | unrealizable |
| `demo-v11_2_UNREAL.aag` | `LTL2AIG/` | unrealizable |
| `halfadder_match.aag` | `hyperLTL/` | realizable |
| `halfadder_nomatch.aag` | `hyperLTL/` | unrealizable |

Each file states its status in its comment section (`STATUS : ...`), which
`tests/solver_checks/check_aiger.py` checks the solver against.

`large/mult16.aag` (from `toy_examples/`, realizable, copied unchanged) is a
16-bit multiplier whose BDDs overflow even a 512 MiB table;
`tests/solver_checks/check_bdd_memory.py` uses it to fill the BDD table.
`check_aiger.py` does not read `large/`.

The SYNTCOMP benchmarks are licensed under the Creative Commons Attribution
4.0 International License (CC BY 4.0, https://creativecommons.org/licenses/by/4.0/);
the authors of each benchmark are named in its comments where given.
