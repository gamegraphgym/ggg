#pragma once

#include "libggg/mean_payoff/graph.hpp"
#include "libggg/solutions/statistics.hpp"
#include "libggg/solvers/solver.hpp"
#include <boost/graph/adjacency_list.hpp>
#include <boost/graph/graph_traits.hpp>
#include <string>

namespace ggg {
namespace mean_payoff {

/// Solution of the MSCA solver (regions, strategies, credits, statistics); values as in MSE:
/// the credit of player 1 where finite, `sum of positive weights + 1` where player 0 wins.
using MSCASolution = ggg::solutions::WithStatistics<
    ggg::solutions::RSQSolution<graph::Graph, ggg::strategy::DeterministicStrategy<graph::Graph>, long long>>;
using MSCASolutionType = MSCASolution;

/**
 * @brief MSCA: the Dorfman/Kaplan/Zwick algorithm for mean-payoff (vertex-weighted) games.
 *
 * Implementation of @cite DBLP:conf/icalp/DorfmanKZ19 with the corrections of Austin and Dell'Erba
 * @cite DBLP:journals/corr/abs-2310-04130. The game is read as an energy game for player 1 with gain -w(v) on every move
 * leaving v, which gives the same credits and regions as the MSE solver; it is then reduced to the
 * finite game of DKZ (Sec. 2.2): opponent vertices that can reach a negative cycle of the opponent part
 * are removed (with a precheck that skips the search when no such cycle is possible), a sink and escape
 * moves of gain -2nW are added, and COMPUTE-ENERGY is run on the result.
 *
 * Strategies: player 1 plays a valid move on its region; player 0's strategy on its region is obtained
 * by a second run on that region with player 0 as energy player and gains (n+1) w(v) - 1, which makes
 * the strict mean-payoff condition of player 0 an energy condition.
 *
 * Statistics: preprocessing time, solving time, strategy time (ms), removed vertices, scaling levels,
 * unit updates and Delta-lifts.
 */
class MSCASolver : public ggg::solvers::Solver<graph::Graph, MSCASolution> {
  public:
    MSCASolution solve(const graph::Graph &graph) override;
    std::string get_name() const override { return "MSCA (Dorfman-Kaplan-Zwick with errata) Solver"; }
};

} // namespace mean_payoff
} // namespace ggg