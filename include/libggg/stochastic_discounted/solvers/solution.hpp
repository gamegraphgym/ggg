#pragma once

#include "libggg/stochastic_discounted/graph.hpp"
#include <boost/range/iterator_range.hpp>
#include <map>

namespace ggg {
namespace stochastic_discounted {

/**
 * @brief Fill a solution from the values and moves a solver computed at the player vertices.
 *
 * A probabilistic vertex gets the expected value of the player vertices it leads to (`distributions`, from
 * graph::get_probabilistic_distributions) and no move. Player 0 wins a vertex iff its value is >= 0. Player vertices get the move
 * in `moves` if it has one (an entry >= 0).
 */
template <typename Solution>
void set_solution(const graph::Graph &g, const std::vector<graph::Distribution> &distributions,
                  const std::map<graph::Vertex, double> &values,
                  const std::map<graph::Vertex, int> &moves, Solution &solution) {
    for (const auto v : boost::make_iterator_range(boost::vertices(g))) {
        double value = 0.0;
        if (g[v].player == -1) {
            for (const auto &[target, probability] : distributions[v]) {
                value += probability * values.at(target);
            }
        } else {
            value = values.at(v);
            const auto move = moves.find(v);
            if (move != moves.end() && move->second >= 0) {
                solution.set_strategy(v, move->second);
            }
        }
        solution.set_value(v, value);
        solution.set_winning_player(v, value >= 0 ? 0 : 1);
    }
}

} // namespace stochastic_discounted
} // namespace ggg
