#pragma once

// The reachability game of the API overview (docs/api_overview.md, "Solvers on the Arena"): the example is
// compiled and run by test_reachability_example.cpp and test_symbolic_arena.cpp, so that it cannot go stale.

#include "libggg/arena/arena.hpp"
#include "libggg/arena/attractor.hpp"
#include "libggg/graphs/graph_utilities.hpp"
#include <boost/graph/graph_traits.hpp>
#include <string>
#include <utility>
#include <vector>

namespace reachability {

#define REACHABILITY_VERTEX_FIELDS(X) \
    X(std::string, name, "")          \
    X(int, player, -1)                \
    X(bool, target, false)
#define REACHABILITY_EDGE_FIELDS(X)  /* none */
#define REACHABILITY_GRAPH_FIELDS(X) /* none */
DEFINE_GAME_GRAPH(REACHABILITY_VERTEX_FIELDS, REACHABILITY_EDGE_FIELDS, REACHABILITY_GRAPH_FIELDS)
#undef REACHABILITY_VERTEX_FIELDS
#undef REACHABILITY_EDGE_FIELDS
#undef REACHABILITY_GRAPH_FIELDS

// snippet: begin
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
// snippet: end

/// Sample game: 0 (player 0) moves to 1 (player 1) or to 3 (a sink); 1 moves to the target 2 and, if
/// @p other_is_target, to the target 4, else back to 0. Player 0 wins from 0 iff @p other_is_target.
inline Graph example_game(bool other_is_target) {
    Graph graph;
    const std::vector<std::pair<int, bool>> vertices{{0, false}, {1, false}, {0, true}, {0, false}, {0, true}};
    for (const auto &[player, target] : vertices) {
        add_vertex(graph, std::to_string(num_vertices(graph)), player, target);
    }
    const std::vector<std::pair<int, int>> edges{{0, 1}, {0, 3}, {1, 2}, {1, other_is_target ? 4 : 0}, {2, 2}, {3, 3}, {4, 4}};
    for (const auto &[from, to] : edges) {
        add_edge(graph, from, to);
    }
    return graph;
}

} // namespace reachability
