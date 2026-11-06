#pragma once

#include "libggg/solutions/statistics.hpp"
#include "libggg/solvers/solver.hpp"
#include "libggg/stochastic_discounted/graph.hpp"
#include "libggg/stochastic_discounted/solvers/flat_game.hpp"
#include "libggg/utils/uintqueue.hpp"
#include <boost/dynamic_bitset.hpp>
#include <vector>

namespace ggg {
namespace stochastic_discounted {

using ValueSolutionType = ggg::solutions::WithStatistics<ggg::solutions::RSQSolution<graph::Graph>>;

/**
 * @brief Value iteration algorithm for stochastic discounted games
 *
 * Implementation of the classical value iteration method for solving stochastic
 * discounted games based on @cite DBLP:journals/pnas/Shapley53 and @cite DBLP:books/wi/Puterman94.
 * The algorithm iteratively updates value estimates until convergence using
 * Bellman equations with discounting factors.
 *
 * It stops once the values are within 1e-7 of the optimal values, by the contraction bound.
 * This takes O(log(1 / (1e-7 * (1 - λ))) / (1 - λ)) passes over the graph, where λ is the largest
 * discount, so the run time grows like 1 / (1 - λ) as discounts approach 1; each pass evaluates
 * the out-edges of every vertex. Space: O(|V|).
 *
 * Statistics: `iterations` (passes over the vertices) and `lifts` (value updates).
 *
 * The game is copied once into a FlatGame (flat_game.hpp); the iterations never walk the graph.
 */
class StochasticDiscountedValueSolver : public ggg::solvers::Solver<graph::Graph, ValueSolutionType> {
  public:
    auto solve(const graph::Graph &graph) -> ValueSolutionType override;
    [[nodiscard]] auto get_name() const -> std::string override { return "Value Iteration Stochastic Discounted Game Solver"; }

  private:
    uint lifts;
    uint iterations;
    const graph::Graph *graph_;
    Uintqueue TAtr;
    boost::dynamic_bitset<> BAtr;
    double oldcost;
    std::vector<int> strategy; // vertex -> successor, -1 if none yet
    std::vector<double> sol;   // vertex -> value
};

} // namespace stochastic_discounted
} // namespace ggg
