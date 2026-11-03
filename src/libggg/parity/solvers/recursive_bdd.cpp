#include "libggg/parity/solvers/recursive_bdd.hpp"
#include "libggg/arena/round_game.hpp"
#include "libggg/arena/solution.hpp"
#include "libggg/arena/sylvan_session.hpp"
#include "libggg/arena/symbolic_arena.hpp"
#include "libggg/parity/aiger_game.hpp"
#include "libggg/parity/solvers/recursive_arena.hpp"

namespace ggg {
namespace parity {

RecursiveBddParitySolver::Solution RecursiveBddParitySolver::solve(const graph::Graph &graph) {
    const arena::SylvanSession session(bdd_memory_mib());
    Solution solution;
    session.run([&] {
        const arena::SymbolicArena game(arena::make_arena(graph));
        const auto priorities =
            arena::label_sets(game, arena::vertex_labels(graph, [](const auto &p) { return p.priority; }));
        auto strategy = game.empty_edges();
        const auto won = zielonka(game, priorities, game.full_set(), strategy);
        solution = arena::make_rs_solution(graph, won, strategy);
    });
    return solution;
}

solutions::ISolution RecursiveBddParitySolver::solve(const aiger::Circuit &circuit) {
    const arena::SylvanSession session(bdd_memory_mib());
    solutions::ISolution solution;
    session.run([&] { solution.winner = arena::initial_winner(aiger::make_game(circuit)); });
    return solution;
}

} // namespace parity
} // namespace ggg
