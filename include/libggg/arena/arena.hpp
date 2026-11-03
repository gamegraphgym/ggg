#pragma once

#include "libggg/arena/edge_set.hpp"
#include "libggg/arena/vertex_set.hpp"
#include "libggg/graphs/graph_concepts.hpp"
#include <boost/graph/adjacency_list.hpp>
#include <boost/graph/properties.hpp>
#include <boost/range/iterator_range.hpp>
#include <algorithm>
#include <bit>
#include <cassert>
#include <concepts>
#include <cstddef>
#include <map>
#include <span>
#include <type_traits>
#include <utility>
#include <vector>

namespace ggg {
namespace arena {

/**
 * @brief What solvers need from an arena, whatever its representation
 *
 * Solvers are written once against this concept, which asks set-level
 * questions only, so that a symbolic (BDD) backend (SymbolicArena, symbolic_arena.hpp) can implement every
 * operation on whole sets: a set type with union, intersection, difference,
 * emptiness and insertion of a vertex (to build sets, e.g. label_sets()); the
 * empty and the full vertex set; and the controllable predecessors. The attractor (attractor.hpp)
 * is derived from cpre by default, and a backend may provide a faster
 * overload. Finite-valued labels (priorities, ...) come in as one set per
 * value (label_sets()) or, for non-negative integers, one set per bit
 * (label_bits()), queried with max_label(); the explicit backend
 * overloads max_label() for flat arrays (vertex_labels()). num_vertices()
 * is for sizing input and output only. Backends answer owned_by(player)
 * too, but solvers need ownership only through cpre.
 *
 * Solvers that build strategies need a StrategyArena (without one, they
 * take NoStrategy and compute regions only). Strategies are EdgeSets: sets
 * of moves, built with set-level operations (moves(), the attractor's
 * moves, union, restriction to a domain). An EdgeSet stands for a
 * non-deterministic positional strategy: from each vertex of its domain,
 * any of its moves. A backend may keep any non-empty
 * subset of the moves per vertex (the explicit one keeps one, a symbolic one
 * the whole relation), so solvers only union EdgeSets with disjoint domains.
 * One move per vertex is picked only for output (arena/solution.hpp).
 *
 * Per-vertex access (owners, successors, set members) stays on the explicit
 * backend ExplicitArena, for explicit-only code and for output.
 */
template <typename A>
concept Arena = requires(const A &arena, int player, const typename A::Set &set, typename A::Set &mutable_set) {
    { arena.num_vertices() } -> std::convertible_to<std::size_t>;
    { arena.empty_set() } -> std::same_as<typename A::Set>;
    { arena.full_set() } -> std::same_as<typename A::Set>;
    /// cpre(player, X, within): the vertices of within from which player forces the next vertex into X ⊆ within.
    { arena.cpre(player, set, set) } -> std::same_as<typename A::Set>;
    mutable_set |= set;
    mutable_set &= set;
    mutable_set -= set;
    { set.empty() } -> std::convertible_to<bool>;
    mutable_set.insert(Vertex{});
};

/// An Arena on which solvers also build strategies, as EdgeSets (see Arena).
template <typename A>
concept StrategyArena = Arena<A> && requires(const A &arena, int player, const typename A::Set &set,
                                             const typename A::EdgeSet &edges, typename A::EdgeSet &mutable_edges) {
    { arena.empty_edges() } -> std::same_as<typename A::EdgeSet>;
    /// moves(player, from, into): the moves of player's vertices in from that lead into into.
    { arena.moves(player, set, set) } -> std::same_as<typename A::EdgeSet>;
    mutable_edges |= edges;
    /// Keep only the moves from vertices of the set.
    mutable_edges.restrict_to(set);
};

/**
 * @brief The strategy argument of compute_attractor() and zielonka() that builds no strategy, so that they run on any Arena
 *
 * Its operations do nothing, and the solvers skip moves() for it.
 */
struct NoStrategy {
    NoStrategy &operator|=(const NoStrategy & /*other*/) { return *this; }
    template <typename Set>
    void restrict_to(const Set & /*domain*/) {}
};

/// The strategy argument of compute_attractor() and zielonka() on arena @p A: NoStrategy, or A's EdgeSet if A is a StrategyArena.
template <typename Strategy, typename A>
concept StrategyFor =
    std::same_as<Strategy, NoStrategy> || (StrategyArena<A> && std::same_as<Strategy, typename A::EdgeSet>);

/// An empty strategy of type @p Strategy: arena.empty_edges(), or NoStrategy.
template <typename Strategy, typename A>
    requires StrategyFor<Strategy, A>
Strategy empty_strategy([[maybe_unused]] const A &arena) {
    if constexpr (std::same_as<Strategy, NoStrategy>) {
        return {};
    } else {
        return arena.empty_edges();
    }
}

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
    using EdgeSet = MoveList;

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

    /// The vertices owned by @p player. O(n).
    Set owned_by(int player) const {
        Set result = empty_set();
        for (Vertex v = 0; v < num_vertices(); ++v) {
            if (owner_[v] == player) {
                result.insert(v);
            }
        }
        return result;
    }

    EdgeSet empty_edges() const { return {}; }

    /// For each @p player vertex of @p from with a successor in @p into, one such move. O(n/64 + sum of their out-degrees).
    EdgeSet moves(int player, const Set &from, const Set &into) const {
        EdgeSet result;
        from.for_each([&](Vertex v) {
            if (owner_[v] == player) {
                if (const Vertex w = successor_in(v, into); w != NO_VERTEX) {
                    result.add(v, w);
                }
            }
        });
        return result;
    }

    /**
     * @brief Controllable predecessors: the vertices of @p within from which @p player forces the next vertex into @p x
     *
     * A @p player vertex of @p within is in it if it has a successor in @p x;
     * any other vertex of @p within if it has a successor in @p x and all its
     * successors in @p within lie in @p x (successors outside @p within do
     * not count, as in compute_attractor()). O(n/64 + sum of the out-degrees in @p within).
     *
     * @param x Must be a subset of @p within.
     */
    Set cpre(int player, const Set &x, const Set &within) const {
        Set result = empty_set();
        within.for_each([&](Vertex v) {
            bool some = false;
            bool all = true;
            for (const Vertex w : successors(v)) {
                some = some || x.contains(w);
                all = all && (x.contains(w) || !within.contains(w));
            }
            if (some && (all || owner_[v] == player)) {
                result.insert(v);
            }
        });
        return result;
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
 * @brief Partition the vertices by a finite-valued label: the set of vertices per label value
 *
 * This is how labels such as priorities reach a solver written against
 * Arena: a symbolic backend cannot index a flat array, but it can hold one
 * set per value. Built once, before solving. Example:
 * `label_sets(game, vertex_labels(graph, [](const auto &p) { return p.priority; }))`.
 * O(n log d) time for d distinct values, O(d) sets of space; for
 * SymbolicArena one O(b) cube per vertex, fine for explicit (DOT) inputs,
 * while a symbolic input would provide the per-value sets directly.
 *
 * @param labels Label of each vertex, indexed by vertex id.
 * @return For each value that occurs, the set of vertices with that label.
 */
template <Arena A, typename Label>
std::map<Label, typename A::Set> label_sets(const A &arena, const std::vector<Label> &labels) {
    assert(labels.size() == arena.num_vertices());
    std::map<Label, typename A::Set> sets;
    for (Vertex v = 0; v < labels.size(); ++v) {
        auto it = sets.find(labels[v]);
        if (it == sets.end()) {
            it = sets.emplace(labels[v], arena.empty_set()).first;
        }
        it->second.insert(v);
    }
    return sets;
}

/**
 * @brief The highest label in @p within, and the vertices of @p within with that label (labels as per-value sets)
 *
 * The generic version, for any Arena, over label_sets(): the highest value
 * whose set meets @p within. O(k) set operations, for the k values above it.
 *
 * @param within Must not be empty.
 */
template <Arena A, typename Label>
std::pair<Label, typename A::Set> max_label(const A &arena, const std::map<Label, typename A::Set> &labels,
                                            const typename A::Set &within) {
    auto result = arena.empty_set();
    for (auto it = labels.rbegin(); it != labels.rend(); ++it) {
        result = it->second;
        result &= within;
        if (!result.empty()) {
            return {it->first, std::move(result)};
        }
    }
    assert(false && "max_label: within is empty");
    return {Label{}, std::move(result)};
}

/**
 * @brief A non-negative integer label in binary, as one set per bit: bits[j] = {v : bit j of label(v) is 1}
 *
 * Built by label_bits(), queried with max_label().
 */
template <typename Label, typename Set>
struct LabelBits {
    std::vector<Set> bits;
};

/**
 * @brief Encode a non-negative integer label as one set per bit
 *
 * The binary counterpart of label_sets(): for labels below d, ceil(log2 d)
 * sets (none if all labels are 0) instead of one per value, so that
 * max_label() takes O(log d) set operations. Built once, before solving.
 * Example: `label_bits(game, vertex_labels(graph, [](const auto &p) { return p.priority; }))`.
 * O(n log d) time (one insert per set bit), O(log d) sets of space.
 *
 * @param labels Label of each vertex, indexed by vertex id; each must be non-negative.
 */
template <Arena A, std::integral Label>
LabelBits<Label, typename A::Set> label_bits(const A &arena, const std::vector<Label> &labels) {
    assert(labels.size() == arena.num_vertices());
    assert(std::all_of(labels.begin(), labels.end(), [](Label label) { return label >= 0; }));
    const auto top = labels.empty() ? Label{0} : *std::max_element(labels.begin(), labels.end());
    LabelBits<Label, typename A::Set> result;
    result.bits.assign(std::bit_width(static_cast<std::make_unsigned_t<Label>>(top)), arena.empty_set());
    for (Vertex v = 0; v < labels.size(); ++v) {
        for (std::size_t j = 0; j < result.bits.size(); ++j) {
            if (((labels[v] >> j) & 1) != 0) {
                result.bits[j].insert(v);
            }
        }
    }
    return result;
}

/**
 * @brief The highest label in @p within, and the vertices of @p within with that label (labels in binary)
 *
 * For any Arena, over label_bits(): from the highest bit down, keep the
 * vertices with the bit set if there are any in @p within (and set the bit of
 * the result), else keep them all, as their bit is clear. One intersection and
 * one emptiness test per bit: O(log d) set operations for labels below d.
 *
 * @param within Must not be empty.
 */
template <Arena A, typename Label>
std::pair<Label, typename A::Set> max_label(const A & /*arena*/, const LabelBits<Label, typename A::Set> &labels,
                                            const typename A::Set &within) {
    assert(!within.empty());
    Label top{0};
    auto result = within;
    for (std::size_t j = labels.bits.size(); j-- > 0;) {
        auto with_bit = result;
        with_bit &= labels.bits[j];
        if (!with_bit.empty()) {
            result = std::move(with_bit);
            top |= static_cast<Label>(Label{1} << j);
        }
    }
    return {top, std::move(result)};
}

/**
 * @brief The highest label in @p within, and the vertices of @p within with that label (labels as a flat array)
 *
 * The explicit backend's overload of max_label(): two passes over the
 * members of @p within, O(n/64 + |within|), independent of the number of values.
 *
 * @param labels Label of each vertex, indexed by vertex id (vertex_labels()).
 * @param within Must not be empty.
 */
template <typename Label>
std::pair<Label, VertexSet> max_label(const ExplicitArena &arena, const std::vector<Label> &labels,
                                      const VertexSet &within) {
    assert(!within.empty());
    Label top{};
    bool first = true;
    within.for_each([&](Vertex v) {
        if (first || top < labels[v]) {
            top = labels[v];
            first = false;
        }
    });
    VertexSet result = arena.empty_set();
    within.for_each([&](Vertex v) {
        if (labels[v] == top) {
            result.insert(v);
        }
    });
    return {top, std::move(result)};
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
