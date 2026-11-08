# Command-line tools {#tools}

GGG provides macros to define command-line tools with a uniform interface, input parsing and validation.

All executables are written to `build/bin`.

## Game solvers

The executables for game solvers are called `ggg_X_solver_Y`, where `X` identifies the game graph type and `Y` is the name of the algorithm. For instance, the "priority promotion" algorithm for solving Parity games is compiled into a binary  named `ggg_parity_solver_priority_promotion`.

All solvers share one interface:

```
ggg_X_solver_Y [options] <input>
```

- `<input>`: the game file, or `-` to read standard input. It is required.
- `-f`, `--format plain|json`: output format (default `plain`).
- `-t`, `--time-only`: print only the solve time and, on a second line, the parse time (including validation), in ms.
- `-s`, `--statistics-only`: print the times as `--time-only` does, then the solver's statistics, without the solution; with `-f json`, one JSON object with the time fields and `statistics`.
- `--solver-name`: print the solver's name and exit.
- `--no-validate`: skip the validation of the input, for inputs known to be valid (e.g. generated benchmarks); a solver given an invalid game may then fail or give a wrong answer.
- `-v`, `-vv`, `-vvv`: show more log output on standard error, up to the compiled `LOG_LEVEL` (see [build options](@ref install)).
- `-h`, `--help`: show the options and exit.
- `--bdd-memory <MiB>` (solvers on BDDs, `*_bdd`): memory for the BDDs, 16 to 1048576 MiB (default 1024).

The output lists whatever the solver computes: winning regions (vertex name → winning player), strategies (vertex name → successor) and values. Vertices are identified by their `name`. In JSON the solution is `{"time_parse": <ms>, "time_prep": <ms>, "time_solve": <ms>, "time_total": <ms>, "statistics": {...}, "solution": {"winning_regions": {...}, "strategy": {...}, "values": {...}}}`.

Every solver also reports **statistics** of its run, mostly counters (`msca` and `mse` also record times): in plain output a line `Statistics:` followed by one line `  name: value` each, in JSON the `statistics` object (counters as numbers, notes as strings). On an empty game some solvers record none: the plain output then has no `Statistics:` lines and the JSON object is empty.

| Solvers | Statistics |
|---|---|
| parity `recursive`, `recursive_arena`, `recursive_bdd` (also on AIGER and HOA input) | `subgames_created` (recursive calls on subgames, empty ones included), `max_depth_reached` (0 for the outermost call) |
| parity `priority_promotion` | `queries`, `promotions`, `dominions`, `max_queries_per_dominion`, `max_promotions_per_dominion` |
| parity `progressive_small_progress_measures` | `lifts`, `rounds` (of lifting followed by cycle analysis) |
| Büchi `attractor`, `attractor_arena`, `attractor_bdd` | `rounds` |
| mean-payoff `msca` | `scaling_levels`, `unit_updates`, `delta_lifts`, `removed_vertices`, `preprocessing`, `strategy_player0`, and times `preprocessing_ms`, `solving_ms`, `strategy_player0_ms` |
| mean-payoff `mse` | `iterations`, `lifts`, `strategy_player0`, and times `solving_ms`, `strategy_player0_ms` |
| stochastic discounted `value` | `iterations`, `lifts` |
| stochastic discounted `strategy` | `iterations`, `switches`, `lp_pivots` (simplex pivots, both phases) |
| stochastic discounted `objective` | `iterations`, `switches`, `stales`, `lp_pivots` |

Before solving, the tools validate the game and compress its priorities (keeping their order and parity, so the largest priority is at most the number of vertices). Solvers assume compressed priorities; `time_solve` excludes this preparation, which is reported as `time_prep`.

Exit codes: 0 on success, 2 for a bad command line (unknown option, invalid `--format`, missing or extra `<input>`) or input that cannot be parsed, 3 for a game that fails validation (see [the game conventions](@ref games)), 4 for a BDD solver whose BDD memory (`--bdd-memory`) is full, 1 for any other error (for example a file that cannot be opened).


### Input File Formats {#input_formats}

GGG provides parsing and writing game graphs in [Graphviz DOT](https://graphviz.org/doc/info/lang.html) format with custom attributes for the dynamic properties defined on the graph type.

For example, Parity games graphs have the following vertex attributes:

- `player` (int): owner of the vertex (can be 0 or 1)
- `priority` (int): Priority value for parity condition
  
It also interprets a `String` valued attribute called "label" on edges.  
The following is a valid input format for such a game graph

```dot
digraph ParityGame {
    v0 [player=0, priority=2];
    v1 [player=1, priority=1]; 
    v2 [player=0, priority=0];
    
    v0 -> v1 [label="move"];
    v1 -> v2 [label="choose"];
    v2 -> v0 [label="restart"];
}
```

The reader accepts the part of the DOT language that game files need: one `digraph` with node and edge statements (including chains `a -> b -> c`), graph attributes (`graph [...]`), identifiers, numerals, quoted strings (joined with `+`) and comments (`//`, `/* */`, and lines starting with `#`). Every vertex and edge carries its own attributes: `node [...]` and `edge [...]` defaults are not supported. Vertices are numbered in the sorted order of their identifiers. An attribute with an empty value takes the type's default, and when an attribute is repeated the last value counts. Defaults, undirected and `strict` graphs, subgraphs, ports, HTML strings and backslashes outside quoted strings are rejected with an error, as is a repeated edge.

The parity and Büchi solvers also accept the PGSolver format (standard in benchmark suites, Oink and PGSolver), detected by content:
`parity <max_id>;`, then one `<id> <priority> <owner> <succ>,<succ>,... ["<name>"];` per vertex. Ids may be sparse; a vertex without a (unique) name is named by its id.

```
parity 2;
0 2 0 1;
1 1 1 2 "v1";
2 0 0 0;
```

### AIGER safety games {#aiger}

`ggg_parity_solver_recursive_bdd` (and, expanding it, the explicit parity solvers: see [below](#expand)) also reads a [SYNTCOMP](https://www.syntcomp.org/) safety game given as an [AIGER](https://fmv.jku.at/aiger/) circuit, ASCII (`.aag`) or binary (`.aig`), detected by the header (also on standard input). The game's vertices are the circuit's states, exponentially many in its latches, so the solver never lists them: it builds the game on BDDs (see [the games](@ref games)) and solves it with Zielonka's algorithm, and the output is only the initial winner, without winning regions or strategy: `Initial winner: 0` (JSON `"solution": {"initial_winner": 0}`) means realizable, `1` unrealizable. `time_solve` includes building the BDDs. A circuit with other than exactly one output (or bad-state property), an uninitialised latch, or invariant constraints, justice or fairness properties fails validation (exit code 3).

### Extended-HOA parity games {#hoa}

`ggg_parity_solver_recursive_bdd` (and, expanding it, the explicit parity solvers: see [below](#expand)) also reads a game of the [SYNTCOMP](https://www.syntcomp.org/) parity track: a deterministic, complete parity automaton in the [extended HOA format](https://arxiv.org/abs/1912.05793) (`.ehoa`, also on standard input), detected by its first token `HOA:`, whose `controllable-AP:` header names the controller's atomic propositions. As for AIGER games, its vertices (the automaton's states, and the letters of the environment's APs) are not listed: the solver builds the game as BDDs (see [the games](@ref games)), solves it with Zielonka's algorithm, and outputs only the initial winner (`0`: realizable). The acceptance condition must be a parity condition in HOA's canonical form (whatever `acc-name` says; so `Buchi`, `co-Buchi` and `Rabin 1` are accepted too). Malformed input fails parsing (exit code 2); universal branching, other than one start state, other acceptance conditions, implicit labels, or an automaton that is not deterministic or not complete fail validation (exit code 3).

### Solving AIGER and HOA games explicitly {#expand}

With `GGG_SYMBOLIC`, the explicit parity solvers (`recursive`, `recursive_arena`, `priority_promotion`, `progressive_small_progress_measures`) read AIGER and HOA games too: they build the game as `recursive_bdd` does, expand it in memory as described below, and solve the expanded game. Their output on such input is, as for `recursive_bdd`, the initial winner, and their statistics add `expanded_vertices` and `expanded_edges`; `time_solve` includes building and expanding the game, and `--bdd-memory` caps the BDDs for it (a full table stops the solver with exit code 4).

The backend is in the solver's name and the input format is read from the content: `ggg_parity_solver_recursive_bdd game.ehoa` solves the game symbolically, `ggg_parity_solver_recursive game.ehoa` runs the same algorithm on the expanded game.

To write the expanded game itself, `ggg_parity_expand <input> [-o <file>] [--bdd-memory <MiB>]` writes the explicit parity game of an AIGER or extended-HOA game in DOT, for the explicit solvers (and any other tool that reads DOT). It builds the game as the BDD solver does and lists the rounds reachable from the start: a vertex `s<x>` of the environment (player 1) per state, a vertex `c<n>` of the controller (player 0) per distinct set of next states an environment choice leaves, and a vertex `init` of player 0 that moves to the start state. Player 0 wins `init` if and only if the game is realizable, so `ggg_parity_expand game.ehoa -o game.dot && ggg_parity_solver_priority_promotion game.dot` decides realizability. The game can be exponentially larger than its input; a full BDD table stops the tool with exit code 4.

## Random Game Graph Generators

The executables for random game graph generators are called `ggg_X_generate`, where `X` identifies the game graph type. For instance, a generator for Parity game graphs is compiled into a binary named `ggg_parity_generate`.

Common options:

- `-o`, `--output-dir DIR`: where to write the games (default `./generated`).
- `-c`, `--count N`: number of games (default 1).
- `-vx N`: vertices per game (default 10); `--vertices`, or `--player-vertices` for stochastic discounted games, where it counts the player vertices only.
- `--seed S`: random seed, for reproducible games (default: random; the seed used is printed).
- `-mo`, `-mxo`: minimum and maximum out-degree per vertex (default 1 and the number of vertices, as self-loops are allowed); for stochastic discounted games, per player vertex (default 1 and 3).

Per game type:

- `ggg_parity_generate`: `-mp`, `--max-priority` (default 5).
- `ggg_mean_payoff_generate`: `-mw`, `-mxw`, the weight range (default −10 to 10).
- `ggg_stochastic_discounted_generate`: `-mw`, `-mxw` as above, and `-d`, `--discount` (default 0.95). Player vertices and probabilistic vertices alternate, except that with `--stochastic-successor p` (default 0) each probabilistic vertex also gets, with probability p, an edge to a probabilistic vertex.

Run a generator with `--help` for the full list. Example: `ggg_parity_generate -o games -c 20 -vx 100`.

## Scripts

`extra/scripts` contains:

- `benchmark.sh`: run solvers on a directory of games with a timeout and collect the times (`benchmark.sh <games_dir> <solver_dir> [--time SECONDS] [-o OUTPUT] [--solvers NAME,...]`). Any executable with the solver interface above can be benchmarked.
- `plot_time_by_vertex_count.py`, `plot_time_by_game_index.py`, `plot_performance_by_game_type.py`: plot the benchmark output.
- `ggg_to_dot.py`: turn a game file into a styled Graphviz drawing (shapes and colours by player and attributes).
