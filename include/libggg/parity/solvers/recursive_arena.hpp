#pragma once

#include "libggg/arena/arena.hpp"
#include "libggg/arena/attractor.hpp"
#include "libggg/parity/graph.hpp"
#include "libggg/solvers/solver.hpp"
#include <algorithm>
#include <array>
#include <cassert>
#include <span>
#include <string>
#include <vector>

namespace ggg {
namespace parity {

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
 * recursive calls on traps, carried over.
 *
 * ### Complexity
 * O(m n^d) time for d priorities: each call does
 * two attractors, O(n/64 + n + m), and two recursive calls. Space: a few sets
 * per recursion level (depth at most n), O(depth n / 64) words, plus the strategy.
 *
 * @param priority Priority of each vertex.
 * @param strategy Of size n: for every vertex of @p subgame owned by the player
 *        who wins it, a winning move is written; other entries may change.
 * @return Winning regions of players 0 and 1, a partition of @p subgame.
 */
template <arena::Arena A>
std::array<typename A::Set, 2> zielonka(const A &game, std::span<const int> priority, const typename A::Set &subgame,
                                        std::vector<arena::Vertex> &strategy) {
    using Set = typename A::Set;
    std::array<Set, 2> won{game.empty_set(), game.empty_set()};
    if (subgame.empty()) {
        return won;
    }
    int top_priority = -1;
    subgame.for_each([&](arena::Vertex v) { top_priority = std::max(top_priority, priority[v]); });
    const int player = top_priority % 2;
    const int opponent = 1 - player;

    Set rest = subgame; // the subgame without the player's attractor to the top priority
    {
        Set top = game.empty_set();
        subgame.for_each([&](arena::Vertex v) {
            if (priority[v] == top_priority) {
                top.insert(v);
            }
        });
        rest -= compute_attractor(game, top, player, subgame, &strategy);
    }
    const auto sub = zielonka(game, priority, rest, strategy);

    if (sub[opponent].empty()) {
        subgame.for_each([&](arena::Vertex v) {
            if (priority[v] == top_priority && game.owner(v) == player) {
                strategy[v] = game.successor_in(v, subgame);
                assert(strategy[v] != arena::NO_VERTEX);
            }
        });
        won[player] = subgame;
        return won;
    }

    // The opponent's region in the trap rest stays winning; remove its attractor and solve the remainder.
    const Set lost = compute_attractor(game, sub[opponent], opponent, subgame, &strategy);
    Set remainder = subgame;
    remainder -= lost;
    won = zielonka(game, priority, remainder, strategy);
    won[opponent] |= lost;
    return won;
}

/**
 * @brief Zielonka's recursive algorithm on the explicit arena
 *
 * Same algorithm as RecursiveParitySolver, written once against the
 * arena::Arena concept (see zielonka()). solve() builds the arena and the
 * priority array from the graph, O(n + m), and that time is part of the
 * solve time.
 *
 * Time O(m n^d) for d priorities (see zielonka()); space O(depth n / 64 + m).
 */
class RecursiveArenaParitySolver : public ggg::solvers::Solver<graph::Graph, ggg::solutions::RSSolution<graph::Graph>> {
  public:
    using Solution = ggg::solutions::RSSolution<graph::Graph>;
    Solution solve(const graph::Graph &graph) override;
    std::string get_name() const override { return "Recursive Parity Game Solver (arena)"; }
};

} // namespace parity
} // namespace ggg
