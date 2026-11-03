#pragma once

#include "libggg/arena/arena.hpp"
#include "libggg/arena/edge_set.hpp"
#include "libggg/arena/vertex_set.hpp"
#include <cassert>
#include <concepts>
#include <utility>
#include <vector>

namespace ggg {
namespace arena {

/**
 * @brief Attractor of @p target for @p player within @p within, as the least fixed point of cpre
 *
 * The generic attractor of every Arena (named and ordered as
 * graphs::player_utilities::compute_attractor): A = target, then A ∪=
 * cpre(player, A, within) until nothing is added. This is how a symbolic
 * backend computes attractors. A backend may provide a faster one: a
 * non-template overload, which overload resolution prefers (ExplicitArena's,
 * below; `compute_attractor<A>(...)` still calls this one), or, for
 * NoStrategy, a member `arena.compute_attractor(target, player, within)`
 * that this one calls (RoundArena's). For the set computed see
 * ExplicitArena's overload.
 *
 * ### Complexity
 * At most |A| + 1 rounds, each one cpre, moves() if @p strategy is given,
 * and four set operations.
 *
 * @param target   Must be a subset of @p within.
 * @param strategy An EdgeSet of a StrategyArena, or NoStrategy. If not
 *        null, the attractor strategy is added to it: for each layer, the
 *        moves of @p player's vertices of the layer into the attractor so
 *        far. Following them reaches @p target.
 */
template <Arena A, StrategyFor<A> Strategy = NoStrategy>
typename A::Set compute_attractor(const A &arena, const typename A::Set &target, int player, const typename A::Set &within,
                                  Strategy *strategy = nullptr) {
    if constexpr (std::same_as<Strategy, NoStrategy> && requires { arena.compute_attractor(target, player, within); }) {
        return arena.compute_attractor(target, player, within);
    }
    auto result = target;
    for (;;) {
        auto layer = arena.cpre(player, result, within);
        layer -= result;
        if (layer.empty()) {
            return result;
        }
        if constexpr (!std::same_as<Strategy, NoStrategy>) {
            if (strategy != nullptr) {
                *strategy |= arena.moves(player, layer, result);
            }
        }
        result |= layer;
    }
}

/**
 * @brief Attractor of @p target for @p player in the whole arena, with its strategy, as {attractor, strategy}
 *
 * The shape of graphs::player_utilities::compute_attractor(graph, target,
 * player), for examples and tests. It allocates a fresh strategy per call:
 * solvers that call compute_attractor() many times, such as Zielonka's
 * algorithm, accumulate into one strategy through the out-parameter
 * overloads instead.
 *
 * ### Complexity
 * Same as the out-parameter overload on the whole arena, plus O(1) for the empty strategy.
 *
 * @param target Any set of vertices.
 */
template <StrategyArena A>
std::pair<typename A::Set, typename A::EdgeSet> compute_attractor(const A &arena, const typename A::Set &target,
                                                                  int player) {
    auto strategy = arena.empty_edges();
    auto attractor = compute_attractor(arena, target, player, arena.full_set(), &strategy);
    return {std::move(attractor), std::move(strategy)};
}

/**
 * @brief Attractor of @p target for @p player within the subgame @p within
 *
 * The smallest set A with target ⊆ A ⊆ within such that every @p player
 * vertex of within with a successor in A, and every other vertex of within
 * whose successors in within all lie in A, is in A. From A, @p player
 * forces a visit to @p target while the play stays in @p within. Vertices
 * not owned by @p player (including probabilistic ones) count as adversarial.
 *
 * The explicit backend's overload of the generic attractor (it computes
 * the same set as the generic one), by backward search: a worklist over predecessors,
 * and per opponent vertex an escape counter, set to its out-degree inside
 * @p within when the vertex is first met and decremented per successor
 * attracted.
 *
 * ### Complexity
 * O(n/64 + |A| + E') time, where E' is the number of edges with an endpoint
 * in A: beyond copying @p target, the work is local to A. Space O(n), in a
 * per-thread workspace reused across calls, so that the many small calls of
 * a deep recursion do not each pay O(n).
 *
 * @param target   Must be a subset of @p within.
 * @param strategy If not null: for each @p player vertex in A but not in
 *        @p target, the move into A by which it was attracted is added.
 *        Following these moves reaches @p target.
 */
inline VertexSet compute_attractor(const ExplicitArena &arena, const VertexSet &target, int player, const VertexSet &within,
                                   MoveList *strategy = nullptr) {
    // escapes[v] == NO_VERTEX: v not met yet. Entries set here are reset via touched before returning.
    thread_local std::vector<Vertex> escapes;
    thread_local std::vector<Vertex> worklist;
    thread_local std::vector<Vertex> touched;
    if (escapes.size() < arena.num_vertices()) {
        escapes.resize(arena.num_vertices(), NO_VERTEX);
    }
    worklist.clear();
    touched.clear();
    VertexSet result = target;
    target.for_each([&](Vertex v) {
        assert(within.contains(v));
        worklist.push_back(v);
    });

    for (std::size_t i = 0; i < worklist.size(); ++i) {
        const Vertex current = worklist[i];
        for (const Vertex predecessor : arena.predecessors(current)) {
            if (!within.contains(predecessor) || result.contains(predecessor)) {
                continue;
            }
            if (arena.owner(predecessor) != player) {
                auto &count = escapes[predecessor];
                if (count == NO_VERTEX) {
                    count = 0;
                    for (const Vertex successor : arena.successors(predecessor)) {
                        count += within.contains(successor) ? 1 : 0;
                    }
                    touched.push_back(predecessor);
                }
                if (--count > 0) {
                    continue;
                }
            } else if (strategy != nullptr) {
                strategy->add(predecessor, current);
            }
            result.insert(predecessor);
            worklist.push_back(predecessor);
        }
    }

    for (const Vertex v : touched) {
        escapes[v] = NO_VERTEX;
    }
    return result;
}

static_assert(StrategyArena<ExplicitArena>);

} // namespace arena
} // namespace ggg
