#include "libggg/buechi/solvers/attractor_arena.hpp"
#include "libggg/arena/solution.hpp"

namespace ggg {
namespace buechi {

AttractorArenaSolver::Solution AttractorArenaSolver::solve(const ggg::parity::graph::Graph &graph) {
    const auto game = arena::make_arena(graph);
    const auto priority = arena::vertex_labels(graph, [](const auto &p) { return p.priority; });
    auto accepting = game.empty_set();
    for (arena::Vertex v = 0; v < game.num_vertices(); ++v) {
        if (priority[v] == 1) {
            accepting.insert(v);
        }
    }
    auto strategy = game.empty_edges();
    BuechiStatistics statistics;
    const auto won = attractor_buechi(game, accepting, strategy, &statistics);
    auto solution = arena::make_rs_solution<Solution>(graph, won, strategy);
    set_statistics(statistics, solution);
    return solution;
}

} // namespace buechi
} // namespace ggg
