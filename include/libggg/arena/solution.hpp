#pragma once

#include "libggg/arena/arena.hpp"
#include "libggg/arena/edge_set.hpp"
#include "libggg/arena/vertex_set.hpp"
#include "libggg/solutions/rssolution.hpp"
#include <array>
#include <cassert>
#include <vector>

namespace ggg {
namespace arena {

/**
 * @brief Translate winning regions and a strategy on an arena back to the game graph
 *
 * @p graph must be the graph the arena was made from by make_arena, with
 * vertex descriptors equal to vertex ids (vecS vertex storage). Works for
 * any backend whose sets and EdgeSets list their members with for_each.
 * Each vertex gets its winner, and each vertex with moves in @p strategy
 * one of them, the last one listed: this is where a positional strategy is
 * extracted from an EdgeSet. The explicit one holds one move per vertex; a
 * symbolic one may hold several, all enumerated here.
 *
 * ### Complexity
 * O(n log n) time for the solution's maps, plus enumerating the regions and
 * the moves of @p strategy (SymbolicArena: O(b) per member, b bits per vertex id).
 *
 * @tparam Solution An RSSolution on @p graph, or a type derived from one (e.g. WithStatistics).
 * @param won      Winning regions of players 0 and 1, a partition of the vertices.
 * @param strategy Moves of vertices owned by their winner (asserted).
 */
template <typename Solution, typename GraphType, typename Set, typename EdgeSet>
Solution make_rs_solution(const GraphType &graph, const std::array<Set, 2> &won, const EdgeSet &strategy) {
    Solution solution;
    std::vector<Vertex> move(boost::num_vertices(graph), NO_VERTEX);
    strategy.for_each([&](Vertex from, Vertex to) { move[from] = to; });
    for (const int player : {0, 1}) {
        won[player].for_each([&](Vertex v) {
            const auto vertex = boost::vertex(v, graph);
            solution.set_winning_player(vertex, player);
            if (move[v] != NO_VERTEX) {
                assert(graph[vertex].player == player);
                solution.set_strategy(vertex, boost::vertex(move[v], graph));
            }
        });
    }
    return solution;
}

} // namespace arena
} // namespace ggg
