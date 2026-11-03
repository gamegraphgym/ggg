#pragma once

#include "libggg/arena/arena.hpp"
#include "libggg/arena/attractor.hpp"
#include "libggg/parity/graph.hpp"
#include "libggg/solvers/solver.hpp"
#include <array>
#include <cassert>
#include <string>
#include <vector>

namespace ggg {
namespace buechi {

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
 * @param strategy  Of size n: for every vertex owned by its winner a winning
 *        move is written; other entries may change.
 * @return Winning regions of players 0 and 1, a partition of the vertices.
 */
template <arena::Arena A>
std::array<typename A::Set, 2> attractor_buechi(const A &game, const typename A::Set &accepting,
                                                std::vector<arena::Vertex> &strategy) {
    using Set = typename A::Set;
    constexpr int buechi_player = 1;
    constexpr int opponent = 0;
    const auto move_within = [&](const Set &vertices, int player, const Set &within) {
        vertices.for_each([&](arena::Vertex v) {
            if (game.owner(v) == player) {
                strategy[v] = game.successor_in(v, within);
                assert(strategy[v] != arena::NO_VERTEX);
            }
        });
    };

    std::array<Set, 2> won{game.empty_set(), game.empty_set()};
    Set active = game.full_set();
    while (!active.empty()) {
        Set targets = accepting;
        targets &= active;
        Set avoid = active; // from here, player 0 avoids accepting vertices for good
        avoid -= compute_attractor(game, targets, buechi_player, active, &strategy);

        if (avoid.empty()) {
            move_within(targets, buechi_player, active);
            won[buechi_player] = active;
            break;
        }

        // avoid is a trap for player 1; player 0 wins its attractor.
        move_within(avoid, opponent, avoid);
        const Set lost = compute_attractor(game, avoid, opponent, active, &strategy);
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
 * solve time.
 *
 * Time O(n (n + m)), space O(n + m).
 */
class AttractorArenaSolver
    : public ggg::solvers::Solver<ggg::parity::graph::Graph, ggg::solutions::RSSolution<ggg::parity::graph::Graph>> {
  public:
    using Solution = ggg::solutions::RSSolution<ggg::parity::graph::Graph>;
    Solution solve(const ggg::parity::graph::Graph &graph) override;
    std::string get_name() const override { return "Buechi Game Solver (Iterative Attractor Algorithm, arena)"; }
};

} // namespace buechi
} // namespace ggg
