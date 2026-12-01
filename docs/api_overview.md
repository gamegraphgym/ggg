# API Guide {#api_overview}

This guide covers the core APIs for extending Game Graph Gym with new game types and solvers.

## Adding New Game Types

Game Graph Gym uses X-macros to automatically generate graph types and utility functions. To add a new game type, you just need to define the vertex, edge, and graph properties and then call the `DEFINE_GAME_GRAPH` macro as follows.

```cpp
// my_graph.hpp
#include <libggg/graphs/graph_utilities.hpp>

// Define vertex properties with explicit default values
// Each field requires: F(type, name, default_value)
#define VERTEX_FIELDS(F) \
    F(std::string, name, "") \
    F(int, player, -1) \
    F(int, custom_property, 0)

// Define edge properties with explicit default values
#define EDGE_FIELDS(F) \
    F(std::string, label, "")

// Define graph properties with explicit default values (if any)
#define GRAPH_FIELDS(F) \
    F(std::string, title, "")

// Generate the complete graph type with utilities
DEFINE_GAME_GRAPH(VERTEX_FIELDS, EDGE_FIELDS, GRAPH_FIELDS)

// Optionally add utilities specific to your graph type
inline bool is_valid(const MyGraph &graph) {
    return true;
}
```

This will generate (in the call-site namespace)

- `Graph` - a Boost adjacency_list alias with the declared bundled properties
- `Vertex`, `Edge` - descriptor type aliases
- `add_vertex()` and `add_edge()` - convenience helpers whose parameter lists
    match the declared vertex/edge fields
- `parse_dot(std::istream&)` and `parse_dot(const std::string&)` - DOT parsers that
    return `std::shared_ptr<Graph>` and throw `ggg::graphs::ParseError` on malformed input
- `write_dot(std::ostream&)` and `write_dot(const std::string&)` - DOT writers

To use the generated types and functions:

```cpp
#include "my_graph.hpp"

// Create graph and add vertices with named parameters
Graph graph;
const auto v1 = add_vertex(graph, "vertex1", 0, 42);
const auto v2 = add_vertex(graph, "vertex2", 1, 24);

// Add edges with properties
add_edge(graph, v1, v2, "edge_label");

// Parse from file or stream
auto graph_ptr = parse_dot("input.dot");
auto graph_ptr2 = parse_dot(std::cin);

// Write to file or stream
write_dot(*graph_ptr, "output.dot");
write_dot(*graph_ptr, std::cout);
```

## Graph Validation

Game Graph Gym provides a validator system for checking that parsed graphs are valid for the intended use. Validators check graph properties and throw `GraphValidationError` on failure.

### Using Built-in Validators

Each graph type provides a `StandardValidator` that checks game-specific constraints. For example, parity graphs:

```cpp
#include "libggg/parity/graph.hpp"

using namespace ggg::parity::graph;

Graph graph;
// ... construct graph ...

// Validate using StandardValidator
try {
    StandardValidator::validate(graph);
    // Checks: 2 players (0,1), non-negative priorities, out-degree >= 1, unique names
} catch (const ggg::graphs::GraphValidationError& e) {
    std::cerr << "Validation failed: " << e.what() << std::endl;
}
```

Similarly for mean-payoff games:

```cpp
#include "libggg/mean_payoff/graph.hpp"

using namespace ggg::mean_payoff::graph;
StandardValidator::validate(graph);  // Checks: 2 players (0,1), out-degree >= 1, unique names
```

And stochastic discounted games:

```cpp
#include "libggg/stochastic_discounted/graph.hpp"

using namespace ggg::stochastic_discounted::graph;
StandardValidator::validate(graph);
// Checks: players in {-1, 0, 1}, out-degree >= 1, 
//         probabilities sum to 1.0 for player -1 vertices,
//         discounts in (0,1) for non-probabilistic vertices,
//         unique names, every cycle of probabilistic vertices can be left
```

### Creating Custom Validators

Validators are composable using `CompositeValidator`. Create custom combinations for specific needs:

```cpp
#include "libggg/parity/graph.hpp"
#include "libggg/graphs/validator.hpp"
#include "libggg/graphs/player_utilities.hpp"
#include "libggg/graphs/priority_utilities.hpp"
#include "libggg/graphs/graph_utilities.hpp"

using namespace ggg::parity::graph;
using namespace ggg::graphs;

// Custom validator: 3 players, priorities >= 10, at least 2 outgoing edges
using ThreePlayerValidator = CompositeValidator<
    Graph,
    player_utilities::PlayerValidator<0, 1, 2>,    // 3 players allowed
    priority_utilities::PriorityValidator<10>,     // Min priority = 10
    OutDegreeValidator<2>                          // At least 2 outgoing edges
>;

// Use the custom validator
Graph graph;
// ... construct graph ...
ThreePlayerValidator::validate(graph);
```

Validators with filtering for conditional checks:

```cpp
#include "libggg/graphs/probability_utilities.hpp"
#include "libggg/graphs/discount_utilities.hpp"

// Validate probabilities only for specific vertices
auto prob_filter = [](const Graph& g, auto v) { return g[v].player == -1; };
probability_utilities::ProbabilityValidator::validate(graph, prob_filter);

// Validate discounts with custom range
auto discount_filter = [](const Graph& g, auto v) { return g[v].player != -1; };
discount_utilities::DiscountValidator::validate(graph, discount_filter, 0.5, 0.99);
```

### Available Validators

**Player validators** (`graphs/player_utilities.hpp`):

- `PlayerValidator<AllowedPlayers...>` - checks player values are in the specified list

**Priority validators** (`graphs/priority_utilities.hpp`):

- `PriorityValidator<MinPriority>` - checks priorities >= minimum value (default: 0)

**Probability validators** (`graphs/probability_utilities.hpp`):

- `ProbabilityValidator` - checks probabilities are in (0,1] and sum to 1.0
  - Supports filtering: `validate(graph, filter)` to check only specific vertices
  - Default: `validate(graph)` checks all vertices

**Discount validators** (`graphs/discount_utilities.hpp`):

- `DiscountValidator` - checks discount factors are in configurable range (default: (0,1))
  - Supports filtering: `validate(graph, filter, min, max)` to check only specific vertices
  - Default: `validate(graph)` checks all vertices

**Weight validators** (`graphs/weight_utilities.hpp`):

- `EdgeWeightValidator<MinWeight, MaxWeight>` - checks edge weights are in range
- `VertexWeightValidator<MinWeight, MaxWeight>` - checks vertex weights are in range

**Edge validators** (`graphs/graph_utilities.hpp`):

- `OutDegreeValidator<MinDegree>` - checks minimum outgoing edges per vertex (default: 1)

**Utility validators** (`graphs/validator.hpp`):

- `NoOpValidator` - accepts any graph without checks
- `CompositeValidator<GraphType, Validators...>` - runs multiple validators in sequence

### Validator Integration

Validators are automatically integrated into solver CLI tools via `GGG_GAME_SOLVER_MAIN`. The macro takes four parameters: graph type, parser function, validator type, and solver class:

```cpp
// In your solver main.cpp
#include "libggg/parity/graph.hpp"
#include "libggg/utils/solver_wrapper.hpp"

using namespace ggg::parity;

GGG_GAME_SOLVER_MAIN(
    graph::Graph,                    // Graph type
    graph::parse_dot,                    // Parser function
    graph::StandardValidator,        // Validator (runs after parsing, before solving)
    YourSolver                       // Solver class
)
```

The validator runs automatically after parsing and before solving. If validation fails, a clear error message is displayed and the program exits with a non-zero status code. You can use:

- `graph::StandardValidator` for standard validation rules
- Custom validators for specific constraints
- `ggg::graphs::NoOpValidator` to skip validation entirely

The game type may also be a `std::variant` of inputs, such as `parity::Input` (a graph, an AIGER circuit or an extended-HOA automaton, read by `parity::parse_input`, `libggg/parity/input.hpp`): the wrapper then validates, solves and writes the alternative that was parsed, so the validator and the solver have one overload per alternative (`parity::InputValidator`, `parity::RecursiveBddParitySolver`).

## Adding New Solvers

### Implementing a Solver

To implement a new solver, inherit from the unified `Solver` interface with the appropriate [solution type](#solution-types) and implement the `solve()` method. For example, implement a new solver for parity games, that operates on `ggg::parity::graph::Graph` and produces solutions which encode winning regions only (`RSolution<ggg::parity::graph::Graph>`) as follows.

```cpp
#include "libggg/parity/graph.hpp"
#include "libggg/solvers/solver.hpp"

// Example solver providing winning regions and strategies
class YourSolver : public ggg::solvers::Solver<ggg::parity::graph::Graph, ggg::parity::RSolution> {
public:
    ggg::parity::RSolution solve(const ggg::parity::graph::Graph &game) override {
        ggg::parity::RSolution solution; // Default construct

        const auto [vertices_begin, vertices_end] = boost::vertices(game);

        for (auto it = vertices_begin; it != vertices_end; ++it) {
            const auto vertex = *it;
            const auto winner = computeWinner(game, vertex);
            solution.set_winning_player(vertex, winner);
        }

        return solution;
    }

    std::string get_name() const override {
        return "Your Custom Solver Name";
    }
};
```

You can use the project macro to expose this solver as a CLI, following the pattern used by the shipped tools:

```cpp
// inside tools/parity/solvers/your_solver.cpp
#include "libggg/parity/solvers/your_solver.hpp"
#include "libggg/utils/solver_wrapper.hpp"

using namespace ggg::parity;

GGG_GAME_SOLVER_MAIN(
    graph::Graph,                    // Graph type
    graph::parse_dot,                    // Parser function
    graph::StandardValidator,        // Validator (runs after parsing, before solving)
    YourSolver                       // Solver class
)
```

The macro generates a complete `main()` function that:

1. Parses command-line arguments (among others `-f plain|json`, `--time-only`, `--solver-name`, and `-v` when logging is compiled in)
2. Reads the graph from the input path given as the first positional argument (`-` for stdin) using the provided parser
3. Validates the graph using the specified validator
4. Runs the solver
5. Outputs the solution

The third parameter specifies which validator to use:

- `graph::StandardValidator` - standard validation rules for the game type
- Custom validator types - for specific constraints
- `ggg::graphs::NoOpValidator` - skip validation entirely

See the implementations of existing solvers under `tools/*/solvers/` as examples.

### Solvers on the Arena

A solver can instead be written once against the `ggg::arena::Arena` concept (`include/libggg/arena/`). The concept is set-level, so that a symbolic (BDD) backend can implement it: set algebra on `Set` (`|=`, `&=`, `-=`, `empty()`, `insert(v)`), `empty_set()`, `full_set()`, `cpre(player, X, within)`, and strategies as an `EdgeSet` (`empty_edges()`, `moves(player, from, into)`, `|=`, `restrict_to(domain)`). `compute_attractor(game, target, player, within, &strategy)` is the least fixed point of `cpre`; `ExplicitArena` overloads it with a linear-time backward search. Subgames are sets (bitsets in `ExplicitArena`), so recursion never copies the graph. Finite-valued labels are queried with `max_label`, from per-value sets (`label_sets`) or per-bit sets of a non-negative integer label (`label_bits`, O(log d) set operations for d values) in general, or from a flat array for `ExplicitArena`. In `solve()`, build the arena with `make_arena(graph)`, pull labels into flat arrays with `vertex_labels` (indexed by vertex) and `edge_labels` (indexed by edge id), and map the result back with `make_rs_solution`, which picks one move per vertex. Examples: `include/libggg/parity/solvers/recursive_arena.hpp`, `include/libggg/buechi/solvers/attractor_arena.hpp`.

With the build option `GGG_SYMBOLIC`, `SymbolicArena` (`include/libggg/arena/symbolic_arena.hpp`) implements the concept with BDDs ([Sylvan](https://github.com/trolando/sylvan)): sets are BDDs over the bits of the vertex ids, the edges a relation split by owner, and `cpre` three relational products. It is built from an `ExplicitArena`, and labels come in through `label_bits` (as in `recursive_bdd`) or `label_sets`. All BDD work runs inside `SylvanSession::run`, on one Lace worker (for parallel BDD operations, change `lace_start` in `src/libggg/arena/sylvan_session.cpp`). On unstructured inputs such as random DOT games the `_bdd` solvers are not competitive (about 300 to 500 times slower than the explicit arena at 1k to 20k vertices); BDDs pay off on games with structure, given symbolically. The same templates run on it unchanged: see `src/libggg/parity/solvers/recursive_bdd.cpp` and `src/libggg/buechi/solvers/attractor_bdd.cpp`.

Strategies are optional: the `EdgeSet` operations form the `StrategyArena` concept, and `compute_attractor` and `zielonka` take `NoStrategy` to compute winning regions only, on any `Arena`. `RoundArena` (`include/libggg/arena/round_arena.hpp`) is such an arena, for games given by transition functions (circuits, automata): per round the environment picks inputs u, the controller inputs c, and the state becomes σ(x, u, c), one BDD per state bit, so `cpre` is substitution (Sylvan's `Compose`) and quantification, without a transition relation. Its vertices are both positions of a round, x and (x, u): one vertex per round is only sound for safety games, as Zielonka's subgames must keep some u of a state and drop others. `RoundGame` and `initial_winner` (`include/libggg/arena/round_game.hpp`) solve such a game from its initial vertex; `parity::aiger::make_game` and `parity::hoa::make_game` (`include/libggg/parity/aiger_game.hpp`, `hoa_game.hpp`) build one from an AIGER circuit and from an extended-HOA automaton.

The paper's reachability game shows the layer. A game type with `name`, `player` and `target` vertex fields (declared with `DEFINE_GAME_GRAPH`) and a solver that checks whether player 0 can force a visit to a target from the first vertex; the solver is a template over the arena, so `player0_wins<ExplicitArena>(graph)` becomes `player0_wins<SymbolicArena>(graph)` (inside `SylvanSession::run`) by changing one type. `compute_attractor(arena, target, player)` without a subgame returns `{attractor, strategy}`, like `graphs::player_utilities::compute_attractor` does for a graph; solvers that call it many times pass a strategy to accumulate into instead. The code below is compiled and run by `tests/libggg/arena/test_reachability_example.cpp` and `test_symbolic_arena.cpp` (`tests/libggg/arena/reachability_example.hpp`).

```cpp
/// Can player 0 force a visit to a target vertex from the first vertex? Runs on any arena backend A.
template <ggg::arena::Arena A>
bool player0_wins(const Graph &graph) {
    const A arena(ggg::arena::make_arena(graph));
    auto targets = arena.empty_set();
    const auto [begin, end] = boost::vertices(graph);
    for (const auto v : boost::make_iterator_range(begin, end)) {
        if (graph[v].target) {
            targets.insert(v);
        }
    }
    auto first = arena.empty_set();
    first.insert(0);
    first &= ggg::arena::compute_attractor(arena, targets, 0, arena.full_set());
    return !first.empty();
}
```

## Solution Types

We define different solution capabilities via C++ concepts and inheritance.
Solution types are named `XSolution`, where the prefix `X` indicates what is encoded:
initial state only (`X=I`), winning regions (`R`), a winning strategy (`S`), and quantitative (vertex) values (`Q`).
For instance, `RSSolution<graphs::ParityGraph>`C++ is a type of solution operating on `ParityGraph`s and which can compute a winning `R`egion as well as synthesize a `S`trategy. In more details,

### ISolution<GraphType>

The most basic solution type on `<GraphType>` graphs. It records only the initial winner label for convenience and provides serialization for solution payloads. There is no solved/valid flag in solutions; solvers either return a result or signal errors via logs/exceptions.

See also: [`include/libggg/solutions/isolution.hpp`](https://github.com/gamegraphgym/ggg/blob/main/include/libggg/solutions/isolution.hpp)

### RSolution<GraphType>

Contains info about winning **R**egions.

In addition to the inherited methods of `ISolution`, solutions of this kind implement:

- `is_won_by_player0(vertex)` - Check if vertex is won by player 0
- `is_won_by_player1(vertex)` - Check if vertex is won by player 1
- `get_winning_player(vertex)` - Get winning player (0, 1, or -1)
- `set_winning_player(vertex, player)` - Set winning player for vertex

See also: [`include/libggg/solutions/rsolution.hpp`](https://github.com/gamegraphgym/ggg/blob/main/include/libggg/solutions/rsolution.hpp)

### SSolution<GraphType>

Contains info about a winning **S**trategy

In addition to the inherited methods of `ISolution`, solutions of this kind implement:

- `get_strategy(vertex)` - Get strategic choice for vertex
- `has_strategy(vertex)` - Check if vertex has strategy defined
- `set_strategy(vertex, strategy)` - Set strategy for vertex

There is actually a second generic parameter specifying the type of strategy contained (mixing, deterministic, positional, finite-memory etc). The default is `DeterministicStrategy`, representing deterministic and positional strategies (i.e. mappings from vertices to vertices).

See also: [`include/libggg/solutions/ssolution.hpp`](https://github.com/gamegraphgym/ggg/blob/main/include/libggg/solutions/ssolution.hpp)

### QSolution<GraphType, ValueType>

Contains info about **Q**ualitative (vertex) values of type `ValueType`.

In addition to the inherited methods of `ISolution`, solutions of this kind implement:

- `get_value(vertex)` - Get numerical value for vertex
- `has_value(vertex)` - Check if vertex has value defined
- `set_value(vertex, value)` - Set value for vertex

See also: [`include/libggg/solutions/qsolution.hpp`](https://github.com/gamegraphgym/ggg/blob/main/include/libggg/solutions/qsolution.hpp)

### Combined Solution Types

- **`RSSolution<GraphType>`**: Regions + Strategies (inherits R and S methods)
- **`RQSolution<GraphType, ValueType>`**: Regions + Quantitative values (inherits R and Q methods)
- **`RSQSolution<GraphType, ValueType>`**: All capabilities (inherits R, S, and Q methods)

See also: [`include/libggg/solutions/rssolution.hpp`](https://github.com/gamegraphgym/ggg/blob/main/include/libggg/solutions/rssolution.hpp), [`include/libggg/solutions/rsqsolution.hpp`](https://github.com/gamegraphgym/ggg/blob/main/include/libggg/solutions/rsqsolution.hpp)

Choose the appropriate solution type based on what your solver provides.
