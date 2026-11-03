#pragma once

#include "libggg/arena/arena.hpp"
#include "libggg/arena/attractor.hpp"
#include "libggg/parity/graph.hpp"
#include "libggg/solutions/statistics.hpp"
#include "libggg/solvers/solver.hpp"
#include <array>
#include <cstddef>
#include <string>
#include <utility>

namespace ggg {
namespace buechi {

/// Counters of an attractor_buechi() run, the statistics of the solvers built on it (see set_statistics()).
struct BuechiStatistics {
    std::size_t rounds = 0;     ///< Rounds of the main loop.
    std::size_t attractors = 0; ///< Attractor computations.
};

/// Record @p statistics in @p solution as `rounds` and `attractors`.
inline void set_statistics(const BuechiStatistics &statistics, solutions::StatisticsCapability &solution) {
    solution.set_statistic("rounds", statistics.rounds);
    solution.set_statistic("attractors", statistics.attractors);
}

/**
 * @brief Iterative attractor algorithm for Büchi games on an arena
 *
 * Player 1 wins if a vertex of @p accepting is visited infinitely often
 * @cite DBLP:conf/stacs/Thomas95. Each round, within the active subgame,
 * the vertices from which player 1 cannot force a visit to an accepting
 * vertex form a trap for player 1; player 0 wins its attractor, which is
 * removed. When no such vertex is left, player 1 wins the rest.
 *
 * Strategies: attractor moves; any move inside the active subgame for
 * player 1's accepting vertices, and inside the trap for player 0's.
 *
 * ### Complexity
 * O(n (n + m)) time: at most n rounds of two attractors. Space O(n + m).
 *
 * @param accepting Accepting vertices.
 * @param strategy  A winning strategy is added: for every vertex owned by its winner, its winning moves.
 * @param statistics If given, the counters of the run are added to it.
 * @return Winning regions of players 0 and 1, a partition of the vertices.
 */
template <arena::StrategyArena A>
std::array<typename A::Set, 2> attractor_buechi(const A &game, const typename A::Set &accepting,
                                                typename A::EdgeSet &strategy, BuechiStatistics *statistics = nullptr) {
    using Set = typename A::Set;
    BuechiStatistics ignored;
    BuechiStatistics &counts = statistics != nullptr ? *statistics : ignored;
    constexpr int buechi_player = 1;
    constexpr int opponent = 0;

    std::array<Set, 2> won{game.empty_set(), game.empty_set()};
    Set active = game.full_set();
    while (!active.empty()) {
        ++counts.rounds;
        Set targets = accepting;
        targets &= active;
        auto attracted = game.empty_edges();
        Set avoid = active; // from here, player 0 avoids accepting vertices for good
        avoid -= compute_attractor(game, targets, buechi_player, active, &attracted);
        ++counts.attractors;

        if (avoid.empty()) {
            strategy |= std::move(attracted);
            strategy |= game.moves(buechi_player, targets, active);
            won[buechi_player] = active;
            break;
        }

        // avoid is a trap for player 1; player 0 wins its attractor.
        strategy |= game.moves(opponent, avoid, avoid);
        const Set lost = compute_attractor(game, avoid, opponent, active, &strategy);
        ++counts.attractors;
        won[opponent] |= lost;
        active -= lost;
    }
    return won;
}

/**
 * @brief Iterative attractor algorithm for Büchi games on the explicit arena
 *
 * Same algorithm as AttractorSolver, written once against the arena::Arena
 * concept (see attractor_buechi()). solve() builds the arena and the set of
 * priority-1 vertices from the graph, O(n + m), and that time is part of the
 * solve time. Statistics: those of attractor_buechi() (BuechiStatistics).
 *
 * Time O(n (n + m)), space O(n + m).
 */
class AttractorArenaSolver
    : public ggg::solvers::Solver<ggg::parity::graph::Graph,
                                  ggg::solutions::WithStatistics<ggg::solutions::RSSolution<ggg::parity::graph::Graph>>> {
  public:
    using Solution = ggg::solutions::WithStatistics<ggg::solutions::RSSolution<ggg::parity::graph::Graph>>;
    Solution solve(const ggg::parity::graph::Graph &graph) override;
    std::string get_name() const override { return "Buechi Game Solver (Iterative Attractor Algorithm, arena)"; }
};

} // namespace buechi
} // namespace ggg
