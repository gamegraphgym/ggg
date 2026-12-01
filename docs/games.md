# Included Games and Solvers {#games}

We've defined data structures and solvers for some common game types:

- **Büchi Games**: Games with Büchi acceptance conditions
- **Parity Games**: Games with parity winning conditions, also given as SYNTCOMP AIGER safety games or extended-HOA automata, solved on BDDs
- **Mean-Payoff Games**: Games with mean-payoff objectives
- **Stochastic Discounted Games**: Probabilistic games with discounted payoffs

## Conventions

These hold for every game type and are checked when a game is read (each tool's validator; `StandardValidator` for parity, mean-payoff and stochastic games):

- **No dead ends.** Every vertex has at least one successor; games with dead ends are rejected (exit code 3). To model "a player who cannot move loses", give the vertex a self-loop that the other player wins: in a parity game a priority of the opponent's parity; in a Büchi game priority 1 if the opponent is player 1, else 0; in a mean-payoff game weight −W for a player-0 vertex or +W for a player-1 vertex, with W larger than every |weight|.
- **Players** are `0` and `1` (stochastic discounted games also have probabilistic vertices, player `-1`).
- **Vertex names** are non-empty and unique; solver output identifies vertices by name. A vertex without a `name` attribute is named by its DOT id.

Winning conditions:

- **Parity:** the maximal priority seen infinitely often decides: even wins for player 0, odd for player 1.
- **Büchi:** a parity game with priorities `0` and `1`; player 1 wins if a priority-1 vertex is seen infinitely often.
- **Mean-payoff:** player 0 maximises, player 1 minimises the long-run average of vertex weights; player 0 wins where the value is positive, player 1 where it is 0 or negative.
- **Stochastic discounted:** player 0 maximises, player 1 minimises the expected discounted sum of edge weights; player 0 wins where the value is at least 0, and a value that is 0 up to rounding counts as 0. Edges from probabilistic vertices carry probabilities and no weight or discount. They may lead to probabilistic vertices, including along cycles, as long as every cycle of probabilistic vertices can be left: a set of probabilistic vertices with no edge out of it is rejected (exit code 3).
- **AIGER safety (SYNTCOMP):** a parity game with priorities `0` and `1` given as a circuit: each step the environment (player 1) sets the inputs not named `controllable_...`, then the controller (player 0) the others, and the latches take their next values; the controller loses once the output `bad` is 1, and the circuit is realizable if the controller wins from the latches' reset values (the game, an `arena::RoundArena`: `include/libggg/parity/aiger_game.hpp`).
- **Extended HOA (SYNTCOMP parity track):** each step the environment (player 1) sets the APs not listed in `controllable-AP:`, then the controller (player 0) the others, and the deterministic, complete automaton takes the edge whose label holds; the controller wins if the run is accepting (the game, an `arena::RoundArena`: `include/libggg/parity/hoa_game.hpp`).
