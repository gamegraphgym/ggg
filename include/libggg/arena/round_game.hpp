#pragma once

#include "libggg/arena/round_arena.hpp"
#include "libggg/parity/solvers/recursive_arena.hpp"
#include <map>

namespace ggg {
namespace arena {

/// A parity game on a RoundArena, as symbolic inputs (AIGER, HOA) build it: the arena, its priorities and the initial vertex.
struct RoundGame {
    RoundArena arena;
    std::map<int, BddSet> priorities; ///< Per-value sets, for parity::zielonka().
    BddSet initial;                   ///< Usually one environment position (RoundArena::environment_positions()).
};

/**
 * @brief The winner of @p game's initial vertex: 0 if player 0 wins it, else 1 (for several: 0 if player 0 wins one)
 *
 * Runs parity::zielonka() on the whole arena with NoStrategy. Must run
 * inside SylvanSession::run().
 *
 * Time: O(m n^d) attractor steps for d priorities, n vertices and m moves
 * (see parity::zielonka()), each step polynomial in the sizes of the BDDs.
 *
 * @param game The game to solve.
 * @param statistics If given, zielonka()'s counters are added to it.
 */
inline int initial_winner(const RoundGame &game, parity::ZielonkaStatistics *statistics = nullptr) {
    NoStrategy no_strategy;
    const auto won = parity::zielonka(game.arena, game.priorities, game.arena.full_set(), no_strategy, statistics);
    auto initial = game.initial;
    initial &= won[0];
    return initial.empty() ? 1 : 0;
}

} // namespace arena
} // namespace ggg
