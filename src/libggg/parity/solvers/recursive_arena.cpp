#include "libggg/parity/solvers/recursive_arena.hpp"
#include "libggg/arena/solution.hpp"

namespace ggg {
namespace parity {

RecursiveArenaParitySolver::Solution RecursiveArenaParitySolver::solve(const graph::Graph &graph) {
    const auto game = arena::make_arena(graph);
    const auto priority = arena::vertex_labels(graph, [](const auto &p) { return p.priority; });
    auto strategy = game.empty_edges();
    const auto won = zielonka(game, priority, game.full_set(), strategy);
    return arena::make_rs_solution(graph, won, strategy);
}

} // namespace parity
} // namespace ggg
