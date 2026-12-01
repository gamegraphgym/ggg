#pragma once

#include "libggg/stochastic_discounted/solvers/flat_game.hpp"
#include <algorithm>
#include <cmath>
#include <vector>

namespace ggg {
namespace stochastic_discounted {

/// Relative tolerance for a value to count as 0 in set_solution.
inline constexpr double ZERO_RELATIVE = 1e-12;

/**
 * @brief Fill a solution from the values and moves a solver computed at the player vertices.
 *
 * Both are indexed by vertex id. A probabilistic vertex gets the expected value of the player vertices it leads to
 * (`game.reach`) and no move. Player 0 wins a vertex iff its value is >= 0 up to rounding, so that the solvers agree
 * at ties. The rounding is not local (the LP's is -1e-16 even where all weights near a vertex are 0), so it is
 * ZERO_RELATIVE times the largest absolute player value, plus `absolute`, the accuracy of a solver that is only
 * accurate to that much (the value solver: its epsilon). Player vertices get the move in `moves` if it has one (an
 * entry >= 0).
 */
template <typename Solution>
void set_solution(const FlatGame &game, const std::vector<double> &values, const std::vector<int> &moves,
                  Solution &solution, double absolute = 0.0) {
    double largest = 0.0;
    for (const auto v : game.player_vertices) {
        largest = std::max(largest, std::abs(values[v]));
    }
    const double zero = ZERO_RELATIVE * largest + absolute;
    for (arena::Vertex v = 0; v < game.arena.num_vertices(); ++v) {
        double value = 0.0;
        if (game.arena.owner(v) == -1) {
            for (const auto &[target, probability] : game.reach[v]) {
                value += probability * values[target];
            }
        } else {
            value = values[v];
            if (moves[v] >= 0) {
                solution.set_strategy(v, moves[v]);
            }
        }
        solution.set_value(v, value);
        solution.set_winning_player(v, value >= -zero ? 0 : 1);
    }
}

} // namespace stochastic_discounted
} // namespace ggg
