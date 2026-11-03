#pragma once

#include "libggg/arena/vertex_set.hpp"
#include "libggg/graphs/graph_concepts.hpp"
#include <boost/graph/adjacency_list.hpp>
#include <boost/graph/properties.hpp>
#include <boost/range/iterator_range.hpp>
#include <algorithm>
#include <cassert>
#include <concepts>
#include <cstddef>
#include <span>
#include <type_traits>
#include <utility>
#include <vector>

namespace ggg {
namespace arena {

/**
 * @brief What solvers need from an arena, whatever its representation
 *
 * Solvers are written once against this concept. An arena has vertex ids
 * 0 .. n-1 with owners, a set type with the usual set operations (masks
 * over the ids), and the compute_attractor operation, a free function found by
 * argument-dependent lookup (see attractor.hpp). The explicit backend is
 * ExplicitArena; a symbolic (BDD) backend would provide its own Set and
 * attractor. Strategies are vectors indexed by vertex, NO_VERTEX for none.
 */
template <typename A>
concept Arena = requires(const A &arena, Vertex v, int player, const typename A::Set &set, typename A::Set &mutable_set,
                         std::vector<Vertex> *strategy) {
    { arena.num_vertices() } -> std::convertible_to<std::size_t>;
    { arena.owner(v) } -> std::convertible_to<int>;
    { arena.empty_set() } -> std::same_as<typename A::Set>;
    { arena.full_set() } -> std::same_as<typename A::Set>;
    /// A successor of v inside set, or NO_VERTEX.
    { arena.successor_in(v, set) } -> std::same_as<Vertex>;
    { compute_attractor(arena, set, player, set, strategy) } -> std::same_as<typename A::Set>;
    mutable_set.insert(v);
    mutable_set |= set;
    mutable_set &= set;
    mutable_set -= set;
    { set.contains(v) } -> std::convertible_to<bool>;
    { set.empty() } -> std::convertible_to<bool>;
    set.for_each([](Vertex) {});
};

/**
 * @brief Game arena with explicit adjacency: vertex owners and forward and backward CSR arrays
 *
 * Vertices are ids 0 .. n-1. Each vertex is owned by player 0 or 1, or by
 * -1 for probabilistic vertices (not used by any solver yet). Edges are ids
 * 0 .. m-1, their positions in the forward CSR: the edge to successors(v)[k]
 * is first_out_edge(v) + k, and in_edges(v) lists the edges from
 * predecessors(v). The arena is immutable; solvers restrict it to subgames
 * with VertexSet masks.
 *
 * The arena holds structure only. Labels (priorities, weights, discounts,
 * probabilities, ...) live outside it as flat arrays indexed by vertex or
 * edge id (vertex_labels, edge_labels), so no game type needs arena code. A
 * symbolic backend would encode finite-valued labels as sets or relations
 * (e.g. one set per priority); numeric labels stay explicit arrays.
 *
 * ### Complexity
 * Construction O(n + m) time; space O(n + m). All accessors take O(1).
 */
class ExplicitArena {
  public:
    using Set = VertexSet;

    /**
     * @brief Build the arena from vertex owners and forward adjacency in CSR form
     * @param owners       Owner of each vertex; its size n is the number of vertices.
     * @param succ_offsets Size n + 1: the successors of v are succ[succ_offsets[v] .. succ_offsets[v + 1]).
     * @param succ         Successor ids, each < n. Predecessors are listed in increasing order of source.
     */
    ExplicitArena(std::vector<int> owners, std::vector<std::size_t> succ_offsets, std::vector<Vertex> succ)
        : owner_(std::move(owners)), succ_offsets_(std::move(succ_offsets)), succ_(std::move(succ)) {
        const std::size_t n = owner_.size();
        assert(succ_offsets_.size() == n + 1 && succ_offsets_[n] == succ_.size());
        assert(std::all_of(succ_.begin(), succ_.end(), [n](Vertex w) { return w < n; }));
        // Backward CSR by counting sort of the edges by target.
        pred_offsets_.assign(n + 1, 0);
        for (const Vertex w : succ_) {
            ++pred_offsets_[w + 1];
        }
        for (std::size_t v = 0; v < n; ++v) {
            pred_offsets_[v + 1] += pred_offsets_[v];
        }
        pred_.resize(succ_.size());
        in_edges_.resize(succ_.size());
        std::size_t edge = 0;
        std::vector<std::size_t> next(pred_offsets_.begin(), pred_offsets_.end() - 1);
        for (Vertex v = 0; v < n; ++v) {
            for (const Vertex w : successors(v)) {
                in_edges_[next[w]] = edge++;
                pred_[next[w]++] = v;
            }
        }
    }

    std::size_t num_vertices() const { return owner_.size(); }
    int owner(Vertex v) const { return owner_[v]; }
    std::span<const Vertex> successors(Vertex v) const {
        return {succ_.data() + succ_offsets_[v], succ_.data() + succ_offsets_[v + 1]};
    }
    std::span<const Vertex> predecessors(Vertex v) const {
        return {pred_.data() + pred_offsets_[v], pred_.data() + pred_offsets_[v + 1]};
    }
    std::size_t num_edges() const { return succ_.size(); }
    /// Edge id of the edge to successors(v)[0]; the edge to successors(v)[k] has id first_out_edge(v) + k.
    std::size_t first_out_edge(Vertex v) const { return succ_offsets_[v]; }
    /// Edge ids of the edges from predecessors(v), in the same order.
    std::span<const std::size_t> in_edges(Vertex v) const {
        return {in_edges_.data() + pred_offsets_[v], in_edges_.data() + pred_offsets_[v + 1]};
    }

    Set empty_set() const { return Set(num_vertices()); }
    Set full_set() const { return Set(num_vertices(), true); }

    /// The first successor of @p v in @p within, or NO_VERTEX if there is none. O(out-degree).
    Vertex successor_in(Vertex v, const Set &within) const {
        for (const auto w : successors(v)) {
            if (within.contains(w)) {
                return w;
            }
        }
        return NO_VERTEX;
    }

  private:
    std::vector<int> owner_;
    std::vector<std::size_t> succ_offsets_, pred_offsets_;
    std::vector<Vertex> succ_, pred_;
    std::vector<std::size_t> in_edges_; // parallel to pred_
};

/**
 * @brief Pull a per-vertex label of a Boost graph into a flat array indexed by vertex id
 *
 * The id of a vertex is its boost::vertex_index, as in make_arena. Example:
 * `vertex_labels(graph, [](const auto &p) { return p.priority; })`. O(n) time and space.
 *
 * @param get Maps the vertex's bundled properties to its label.
 */
template <typename GraphType, typename Get>
auto vertex_labels(const GraphType &graph, Get get) {
    using Label = std::decay_t<std::invoke_result_t<Get, const typename boost::vertex_bundle_type<GraphType>::type &>>;
    std::vector<Label> labels(boost::num_vertices(graph));
    const auto index = boost::get(boost::vertex_index, graph);
    const auto [vertices_begin, vertices_end] = boost::vertices(graph);
    for (const auto vertex : boost::make_iterator_range(vertices_begin, vertices_end)) {
        labels[index[vertex]] = get(graph[vertex]);
    }
    return labels;
}

/**
 * @brief Pull a per-edge label of a Boost graph into a flat array indexed by edge id
 *
 * @p game must have been made from @p graph by make_arena: the k-th out-edge
 * of a vertex v has id `game.first_out_edge(id of v) + k`. Example:
 * `edge_labels(graph, game, [](const auto &p) { return p.weight; })`. O(m) time and space.
 *
 * @param get Maps the edge's bundled properties to its label.
 */
template <typename GraphType, typename Get>
auto edge_labels(const GraphType &graph, const ExplicitArena &game, Get get) {
    using Label = std::decay_t<std::invoke_result_t<Get, const typename boost::edge_bundle_type<GraphType>::type &>>;
    std::vector<Label> labels(game.num_edges());
    const auto index = boost::get(boost::vertex_index, graph);
    const auto [vertices_begin, vertices_end] = boost::vertices(graph);
    for (const auto vertex : boost::make_iterator_range(vertices_begin, vertices_end)) {
        auto edge_id = game.first_out_edge(index[vertex]);
        const auto [out_begin, out_end] = boost::out_edges(vertex, graph);
        for (const auto edge : boost::make_iterator_range(out_begin, out_end)) {
            labels[edge_id++] = get(graph[edge]);
        }
    }
    return labels;
}

/**
 * @brief Build the explicit arena of a game graph
 *
 * Vertex ids are boost::vertex_index; for the generated game graphs (vecS
 * vertex storage) the id equals the vertex descriptor, so results map back 1:1.
 * O(n + m) time and space.
 */
template <graphs::HasPlayerOnVertices GraphType>
ExplicitArena make_arena(const GraphType &graph) {
    const auto index = boost::get(boost::vertex_index, graph);
    const auto [vertices_begin, vertices_end] = boost::vertices(graph);
    const auto vertices = boost::make_iterator_range(vertices_begin, vertices_end);
    std::vector<std::size_t> offsets(boost::num_vertices(graph) + 1, 0);
    for (const auto vertex : vertices) {
        offsets[index[vertex] + 1] = boost::out_degree(vertex, graph);
    }
    for (std::size_t v = 0; v + 1 < offsets.size(); ++v) {
        offsets[v + 1] += offsets[v];
    }
    std::vector<Vertex> succ(offsets.back());
    for (const auto vertex : vertices) {
        auto next = offsets[index[vertex]];
        const auto [out_begin, out_end] = boost::out_edges(vertex, graph);
        for (const auto edge : boost::make_iterator_range(out_begin, out_end)) {
            succ[next++] = index[boost::target(edge, graph)];
        }
    }
    return {vertex_labels(graph, [](const auto &p) { return static_cast<int>(p.player); }), std::move(offsets),
            std::move(succ)};
}

} // namespace arena
} // namespace ggg
