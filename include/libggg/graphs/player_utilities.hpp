#pragma once

#include "libggg/graphs/graph_concepts.hpp"
#include "libggg/graphs/validator.hpp"
#include <boost/graph/adjacency_list.hpp>
#include <boost/graph/graph_traits.hpp>
#include <algorithm>
#include <cassert>
#include <map>
#include <queue>
#include <set>
#include <vector>

namespace ggg {
namespace graphs {
namespace player_utilities {

/**
 * @brief Validator for player values with configurable allowed players
 *
 * This validator checks that all vertices have player values from a specified set.
 * Template parameters specify which player values are valid (e.g., 0 and 1 for 2-player games).
 *
 * @tparam AllowedPlayers Variadic pack of integers representing valid player values
 *
 * Example usage:
 * @code
 * // 2-player game validator (players 0 and 1)
 * PlayerValidator<0, 1>::validate(graph);
 *
 * // 3-player game validator (players 0, 1, and 2)
 * PlayerValidator<0, 1, 2>::validate(graph);
 * @endcode
 */
template <int... AllowedPlayers>
struct PlayerValidator {
    /**
     * @brief Validate that all vertices have allowed player values
     * @tparam GraphType Graph type with player properties on vertices
     * @param graph The graph to validate
     * @throws GraphValidationError if any vertex has an invalid player value
     */
    template <HasPlayerOnVertices GraphType>
    static void validate(const GraphType &graph) {
        constexpr int allowed[] = {AllowedPlayers...};
        const auto [vertices_begin, vertices_end] = boost::vertices(graph);
        for (const auto &vertex : boost::make_iterator_range(vertices_begin, vertices_end)) {
            const int player = graph[vertex].player;
            const bool is_valid = std::find(std::begin(allowed), std::end(allowed), player) != std::end(allowed);
            if (!is_valid) {
                throw GraphValidationError(
                    "Invalid player value " + std::to_string(player) +
                    " for vertex '" + graph[vertex].name + "' (must be one of the allowed values)");
            }
        }
    }
};

/**
 * @brief Extend an attractor in place by backward search with escape counters
 *
 * The shared core of the attractor computations. Processes the in-edges of
 * every vertex in @p seeds and of every vertex it attracts, within the subgame
 * given by @p in_subgame:
 * - a @p player vertex is attracted by one edge into a processed vertex;
 * - an opponent vertex counts its out-edges to @p unprocessed vertices when it
 *   is first met, and is attracted once an in-edge from a processed vertex has
 *   been seen for each of them.
 *
 * ### Complexity
 * O((k + E') log V) time and O(k) space, where k is the number of seeds and
 * attracted vertices and E' the edges incident to them, plus the cost of the
 * callbacks.
 *
 * @param graph      The game graph (bidirectional).
 * @param player     The player whose attractor is computed (0 or 1).
 * @param seeds      Attractor vertices whose in-edges have not been processed;
 *                   read before the first callback. They must lie in the subgame.
 * @param in_subgame Predicate: the vertex belongs to the subgame.
 * @param in_attractor Predicate: the vertex is in the attractor (seeds included).
 * @param unprocessed Predicate: the vertex is in the subgame and is not an
 *        attractor vertex whose in-edges were processed before this call. When
 *        every attractor vertex is a seed, this is @p in_subgame.
 * @param attract    Callback `bool attract(vertex, successor)`, called for each
 *        edge from a @p player vertex to a processed vertex and for each opponent
 *        vertex without escapes: if @c vertex is not yet in the attractor, it adds
 *        it with strategy @c successor and returns true; otherwise returns false.
 */
template <HasPlayerOnVertices GraphType, typename Seeds, typename InSubgame, typename InAttractor,
          typename Unprocessed, typename Attract>
inline void extend_attractor(const GraphType &graph, int player, const Seeds &seeds, InSubgame in_subgame,
                             InAttractor in_attractor, Unprocessed unprocessed, Attract attract) {
    using VertexDescriptor = typename boost::graph_traits<GraphType>::vertex_descriptor;
    std::queue<VertexDescriptor> worklist;
    std::map<VertexDescriptor, std::size_t> escapes; // opponent vertex -> successors not yet processed

    for (const auto &vertex : seeds) {
        assert(in_subgame(vertex) && in_attractor(vertex));
        worklist.push(vertex);
    }

    while (!worklist.empty()) {
        const auto current = worklist.front();
        worklist.pop();

        for (const auto &edge : boost::make_iterator_range(boost::in_edges(current, graph))) {
            const auto predecessor = boost::source(edge, graph);
            if (!in_subgame(predecessor)) {
                continue;
            }
            if (graph[predecessor].player != player) {
                if (in_attractor(predecessor)) {
                    continue;
                }
                auto [it, first] = escapes.try_emplace(predecessor, 0);
                if (first) {
                    for (const auto &out : boost::make_iterator_range(boost::out_edges(predecessor, graph))) {
                        it->second += unprocessed(boost::target(out, graph)) ? 1 : 0;
                    }
                }
                assert(it->second > 0);
                if (--it->second > 0) {
                    continue;
                }
            }
            if (attract(predecessor, current)) {
                worklist.push(predecessor);
            }
        }
    }
}

/**
 * @brief Compute the attractor set for a player to force reaching a target set
 *
 * Computes the largest set of vertices from which @p player can force the play
 * to reach at least one vertex in @p target, regardless of the opponent's
 * strategy.  The result also contains a positional witness strategy for
 * @p player on those vertices.
 *
 * A backward search from @p target (see extend_attractor): a @p player vertex
 * is attracted by one edge into the attractor, an opponent vertex once a
 * counter of its successors outside the attractor drops to 0.
 *
 * ### Complexity
 * O((V + E) log V) time and O(V) space; each edge is visited at most twice.
 *
 * @tparam GraphType Any graph type satisfying @c HasPlayerOnVertices and
 *         providing bidirectional edge traversal.
 * @param graph  The game graph.
 * @param target Seed set of vertices to attract to; included in the result.
 * @param player The player whose attractor is computed (0 or 1).
 * @param subgame The attractor is computed in the subgame induced by these
 *        vertices: other vertices and edges into them are ignored. nullptr
 *        (the default) means the whole graph. @p target must lie within it.
 * @return A pair `{attractor, strategy}` where @c attractor is the full
 *         attractor set and @c strategy maps each attracted @p player-owned
 *         vertex to a successor inside the attractor (and each attracted
 *         opponent vertex to its first successor).
 */
template <HasPlayerOnVertices GraphType>
inline std::pair<std::set<typename boost::graph_traits<GraphType>::vertex_descriptor>,
                 std::map<typename boost::graph_traits<GraphType>::vertex_descriptor,
                          typename boost::graph_traits<GraphType>::vertex_descriptor>>
compute_attractor(const GraphType &graph,
                  const std::set<typename boost::graph_traits<GraphType>::vertex_descriptor> &target,
                  int player,
                  const std::set<typename boost::graph_traits<GraphType>::vertex_descriptor> *subgame = nullptr) {
    using VertexDescriptor = typename boost::graph_traits<GraphType>::vertex_descriptor;
    std::set<VertexDescriptor> attractor = target;
    std::map<VertexDescriptor, VertexDescriptor> strategy;

    const auto in_subgame = [subgame](VertexDescriptor v) { return subgame == nullptr || subgame->count(v) > 0; };

    extend_attractor(
        graph, player, target, in_subgame, [&attractor](VertexDescriptor v) { return attractor.count(v) > 0; },
        in_subgame,
        [&](VertexDescriptor vertex, VertexDescriptor successor) {
            if (!attractor.insert(vertex).second) {
                return false;
            }
            strategy[vertex] = graph[vertex].player == player
                                   ? successor
                                   : boost::target(*boost::out_edges(vertex, graph).first, graph);
            return true;
        });

    return {attractor, strategy};
}

/**
 * @brief Get all vertices controlled by a specific player
 * @tparam GraphType Any graph type satisfying HasPlayerOnVertices concept
 * @param graph The graph to search
 * @param player Player to search for (typically 0 or 1)
 * @return Vector of vertices controlled by the given player
 */
template <HasPlayerOnVertices GraphType>
inline std::vector<typename boost::graph_traits<GraphType>::vertex_descriptor>
get_vertices_by_player(const GraphType &graph, int player) {
    using VertexDescriptor = typename boost::graph_traits<GraphType>::vertex_descriptor;
    std::vector<VertexDescriptor> result;

    const auto [vertices_begin, vertices_end] = boost::vertices(graph);
    std::copy_if(vertices_begin, vertices_end, std::back_inserter(result),
                 [&graph, player](const auto &vertex) {
                     return graph[vertex].player == player;
                 });
    return result;
}

/**
 * @brief Get distribution of vertices by player
 * @tparam GraphType Any graph type satisfying HasPlayerOnVertices concept
 * @param graph The graph to analyze
 * @return Map from player ID to count of vertices controlled by that player
 */
template <HasPlayerOnVertices GraphType>
inline std::map<int, int> get_player_distribution(const GraphType &graph) {
    std::map<int, int> distribution;
    const auto [vertices_begin, vertices_end] = boost::vertices(graph);
    std::for_each(vertices_begin, vertices_end, [&graph, &distribution](const auto &vertex) {
        distribution[graph[vertex].player]++;
    });
    return distribution;
}

/**
 * @brief Get all unique player IDs in the graph
 * @tparam GraphType Any graph type satisfying HasPlayerOnVertices concept
 * @param graph The graph to analyze
 * @return Vector of unique player IDs sorted in ascending order
 */
template <HasPlayerOnVertices GraphType>
inline std::vector<int> get_unique_players(const GraphType &graph) {
    std::vector<int> unique_players;
    auto distribution = get_player_distribution(graph);
    unique_players.reserve(distribution.size());

    for (const auto &[player, _] : distribution) {
        unique_players.push_back(player);
    }
    return unique_players;
}

} // namespace player_utilities
} // namespace graphs
} // namespace ggg
