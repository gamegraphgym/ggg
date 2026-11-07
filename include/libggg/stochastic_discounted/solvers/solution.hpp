#pragma once

#include "libggg/stochastic_discounted/solvers/flat_game.hpp"
#include <vector>

namespace ggg {
namespace stochastic_discounted {

/**
 * @brief Fill a solution from the values and moves a solver computed at the player vertices.
 *
 * Both are indexed by vertex id. A probabilistic vertex gets the expected value of the player vertices it leads to
 * (`game.reach`) and no move. Player 0 wins a vertex iff its value is >= 0. Player vertices get the move in `moves`
 * if it has one (an entry >= 0).
 */
template <typename Solution>
void set_solution(const FlatGame &game, const std::vector<double> &values, const std::vector<int> &moves,
                  Solution &solution) {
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
        solution.set_winning_player(v, value >= 0 ? 0 : 1);
    }
}

} // namespace stochastic_discounted
} // namespace ggg
