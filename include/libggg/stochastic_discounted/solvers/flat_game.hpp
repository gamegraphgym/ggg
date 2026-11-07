#pragma once

#include "libggg/arena/arena.hpp"
#include "libggg/stochastic_discounted/graph.hpp"
#include <cstddef>
#include <utility>
#include <vector>

namespace ggg {
namespace stochastic_discounted {

/// Distribution over player vertices, as (vertex, probability) pairs in increasing order of vertex.
using FlatDistribution = std::vector<std::pair<arena::Vertex, double>>;

/// The empty distribution, reached by an edge from a probabilistic vertex (FlatGame::reach_through()).
inline const FlatDistribution NO_REACH;

/**
 * @brief A stochastic discounted game copied into flat arrays, for the solvers
 *
 * The structure is an arena::ExplicitArena, with owner -1 for probabilistic vertices. It lists successors and
 * predecessors in the order of Boost's out- and in-edges, which the graph types keep sorted (setS edge lists), so
 * solvers break ties as on the graph. Edge weights and discounts are arrays indexed by edge id. reach[v] is the
 * distribution over player vertices that entering v leads to (graph::get_probabilistic_distributions), in increasing
 * order of vertex, so a sum over it adds up in the same order as over a graph::Distribution.
 *
 * Construction O(n + m) plus get_probabilistic_distributions; space O(n + m + the sizes of the distributions).
 */
struct FlatGame {
    arena::ExplicitArena arena;
    std::vector<double> weight;                 ///< per edge id
    std::vector<double> discount;               ///< per edge id
    std::vector<FlatDistribution> reach;        ///< per vertex
    std::vector<arena::Vertex> player_vertices; ///< the vertices of players 0 and 1, in increasing order

    explicit FlatGame(const graph::Graph &graph)
        : arena(arena::make_arena(graph)),
          weight(arena::edge_labels(graph, arena, [](const auto &props) { return props.weight; })),
          discount(arena::edge_labels(graph, arena, [](const auto &props) { return props.discount; })) {
        const auto distributions = graph::get_probabilistic_distributions(graph);
        reach.reserve(distributions.size());
        for (const auto &distribution : distributions) {
            reach.emplace_back(distribution.begin(), distribution.end());
        }
        for (arena::Vertex v = 0; v < arena.num_vertices(); ++v) {
            if (arena.owner(v) != -1) {
                player_vertices.push_back(v);
            }
        }
    }

    /// The successor that edge @p e of @p source leads to.
    arena::Vertex target(arena::Vertex source, std::size_t e) const {
        return arena.successors(source)[e - arena.first_out_edge(source)];
    }

    /// Distribution over the player vertices reached by the edge @p source -> @p successor (empty for a
    /// probabilistic source), as graph::get_reachable_through_probabilistic.
    const FlatDistribution &reach_through(arena::Vertex source, arena::Vertex successor) const {
        return arena.owner(source) == -1 ? NO_REACH : reach[successor];
    }
};

} // namespace stochastic_discounted
} // namespace ggg
