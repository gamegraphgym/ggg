#pragma once

#include "libggg/arena/arena.hpp"
#include "libggg/arena/attractor.hpp"
#include "libggg/parity/graph.hpp"
#include "libggg/solutions/statistics.hpp"
#include "libggg/solvers/solver.hpp"
#include <algorithm>
#include <array>
#include <concepts>
#include <cstddef>
#include <string>
#include <utility>

namespace ggg {
namespace parity {

/// Counters of a zielonka() run, the statistics of the solvers built on it (see set_statistics()).
struct ZielonkaStatistics {
    std::size_t recursive_calls = 0; ///< Calls, including the outermost one and those on empty subgames.
    std::size_t max_depth = 0;       ///< Deepest nesting of calls; 0 for the outermost one.
    std::size_t attractors = 0;      ///< Attractor computations.
    std::size_t depth = 0;           ///< Nesting of the call in progress, kept by zielonka().
};

/// Record @p statistics in @p solution as `recursive_calls`, `max_depth` and `attractors`.
inline void set_statistics(const ZielonkaStatistics &statistics, solutions::StatisticsCapability &solution) {
    solution.set_statistic("recursive_calls", statistics.recursive_calls);
    solution.set_statistic("max_depth", statistics.max_depth);
    solution.set_statistic("attractors", statistics.attractors);
}

/**
 * @brief Zielonka's recursive algorithm on an arena
 *
 * Solves the parity game (max priority seen infinitely often; even: player 0
 * wins) on the subgame @p subgame, which must be closed (every vertex has a
 * successor in it). Subgames are sets of the arena, never copies
 * @cite DBLP:journals/tcs/Zielonka98.
 *
 * Strategies: attractor moves; for the top-priority vertices of the player
 * who wins the whole subgame, any move inside it; and the strategies of the
 * recursive calls on traps, carried over. With arena::NoStrategy as
 * @p strategy, only the regions are computed, on any arena::Arena.
 *
 * ### Complexity
 * O(m n^d) time for d priorities: each call does
 * two attractors, O(n/64 + n + m), max_label(), and two recursive calls. Space: a few sets
 * per recursion level (depth at most n), O(depth n / 64) words, plus the strategies, O(n) moves.
 *
 * @param priorities Priorities in a form max_label() takes: one set per bit
 *        (label_bits(), O(log d) set operations per call) or per value
 *        (label_sets()), or for the explicit arena a flat array (vertex_labels()).
 * @param strategy A winning strategy on @p subgame is added: for every vertex owned by the player who wins it,
 *        its winning moves.
 * @param statistics If given, the counters of this call and the calls it makes are added to it.
 * @return Winning regions of players 0 and 1, a partition of @p subgame.
 */
template <arena::Arena A, typename Priorities, arena::StrategyFor<A> Strategy>
std::array<typename A::Set, 2> zielonka(const A &game, const Priorities &priorities, const typename A::Set &subgame,
                                        Strategy &strategy, ZielonkaStatistics *statistics = nullptr) {
    using Set = typename A::Set;
    ZielonkaStatistics ignored;
    ZielonkaStatistics &counts = statistics != nullptr ? *statistics : ignored;
    ++counts.recursive_calls;
    counts.max_depth = std::max(counts.max_depth, counts.depth);
    std::array<Set, 2> won{game.empty_set(), game.empty_set()};
    if (subgame.empty()) {
        return won;
    }
    const auto [top_priority, top] = max_label(game, priorities, subgame);
    const int player = top_priority % 2;
    const int opponent = 1 - player;

    auto attracted = arena::empty_strategy<Strategy>(game);
    Set rest = subgame; // the subgame without the player's attractor to the top priority
    rest -= compute_attractor(game, top, player, subgame, &attracted);
    ++counts.attractors;
    auto sub_strategy = arena::empty_strategy<Strategy>(game);
    ++counts.depth;
    const auto sub = zielonka(game, priorities, rest, sub_strategy, &counts);
    --counts.depth;

    if (sub[opponent].empty()) {
        strategy |= std::move(sub_strategy);
        strategy |= std::move(attracted);
        if constexpr (!std::same_as<Strategy, arena::NoStrategy>) {
            strategy |= game.moves(player, top, subgame);
        }
        won[player] = subgame;
        return won;
    }

    // The opponent's region in the trap rest stays winning; remove its attractor and solve the remainder.
    sub_strategy.restrict_to(sub[opponent]);
    strategy |= std::move(sub_strategy);
    const Set lost = compute_attractor(game, sub[opponent], opponent, subgame, &strategy);
    ++counts.attractors;
    Set remainder = subgame;
    remainder -= lost;
    ++counts.depth;
    won = zielonka(game, priorities, remainder, strategy, &counts);
    --counts.depth;
    won[opponent] |= lost;
    return won;
}

/**
 * @brief Zielonka's recursive algorithm on the explicit arena
 *
 * Same algorithm as RecursiveParitySolver, written once against the
 * arena::Arena concept (see zielonka()). solve() builds the arena and the
 * priority array from the graph, O(n + m), and that time is part of the
 * solve time. Statistics: those of zielonka() (ZielonkaStatistics).
 *
 * Time O(m n^d) for d priorities (see zielonka()); space O(depth n / 64 + m).
 */
class RecursiveArenaParitySolver
    : public ggg::solvers::Solver<graph::Graph, ggg::solutions::WithStatistics<ggg::solutions::RSSolution<graph::Graph>>> {
  public:
    using Solution = ggg::solutions::WithStatistics<ggg::solutions::RSSolution<graph::Graph>>;
    Solution solve(const graph::Graph &graph) override;
    std::string get_name() const override { return "Recursive Parity Game Solver (arena)"; }
};

} // namespace parity
} // namespace ggg
