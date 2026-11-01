#pragma once

#include "libggg/arena/arena.hpp"
#include "libggg/arena/vertex_set.hpp"
#include "libggg/solutions/rssolution.hpp"
#include <array>
#include <vector>

namespace ggg {
namespace arena {

/**
 * @brief Translate winning regions and a strategy on an arena back to the game graph
 *
 * @p graph must be the graph @p game was made from by make_arena, with
 * vertex descriptors equal to vertex ids (vecS vertex storage). Each vertex
 * gets its winner; a vertex owned by its winner gets its move in @p strategy
 * (if not NO_VERTEX). O(n log n) time, for the solution's maps.
 *
 * @param won Winning regions of players 0 and 1, a partition of the vertices.
 */
template <typename GraphType>
solutions::RSSolution<GraphType> make_rs_solution(const GraphType &graph, const ExplicitArena &game,
                                                  const std::array<VertexSet, 2> &won,
                                                  const std::vector<Vertex> &strategy) {
    solutions::RSSolution<GraphType> solution;
    for (const int player : {0, 1}) {
        won[player].for_each([&](Vertex v) {
            const auto vertex = boost::vertex(v, graph);
            solution.set_winning_player(vertex, player);
            if (game.owner(v) == player && strategy[v] != NO_VERTEX) {
                solution.set_strategy(vertex, boost::vertex(strategy[v], graph));
            }
        });
    }
    return solution;
}

} // namespace arena
} // namespace ggg
