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
 * vertex descriptors equal to vertex ids (vecS vertex storage). Each vertex
 * gets its winner, and each move of @p strategy becomes the strategy of its
 * source. This is where a positional strategy is extracted from the
 * EdgeSet: the explicit one already holds one move per vertex. A symbolic
 * backend would pick one move per vertex here, e.g. by enumerating the
 * cubes of the relation restricted to each source (or by narrowing it with
 * a pick-one-successor operation), or keep the relation if the output format
 * allows non-deterministic strategies. O(n log n) time, for the solution's maps.
 *
 * @param won      Winning regions of players 0 and 1, a partition of the vertices.
 * @param strategy Moves of vertices owned by their winner (asserted), at most one per vertex.
 */
template <typename GraphType>
solutions::RSSolution<GraphType> make_rs_solution(const GraphType &graph, const std::array<VertexSet, 2> &won,
                                                  const MoveList &strategy) {
    solutions::RSSolution<GraphType> solution;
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
