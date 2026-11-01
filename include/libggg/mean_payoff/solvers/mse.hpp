#pragma once

#include "libggg/mean_payoff/graph.hpp"
#include "libggg/solutions/statistics.hpp"
#include "libggg/solvers/solver.hpp"
#include <boost/graph/adjacency_list.hpp>
#include <boost/graph/graph_traits.hpp>
#include <string>

namespace ggg {
namespace mean_payoff {

/// Solution of the MSE solver: regions, strategies, values (credit of player 1, or
/// `sum of positive weights + 1` where player 0 wins), statistics.
using MSESolution = ggg::solutions::WithStatistics<
    ggg::solutions::RSQSolution<graph::Graph, ggg::strategy::DeterministicStrategy<graph::Graph>, long long>>;
using SolutionType = MSESolution;

/**
 * @brief MSE (Mean payoff Solver using Energy games) solver for mean payoff vertex games
 *
 * Small energy progress measures of @cite DBLP:journals/fmsd/BrimCDGR11, in the implementation with
 * support counters used as a baseline in @cite DBLP:journals/iandc/BenerecettiDM24. The game is read as
 * an energy game for player 1 (cost(v) >= cost(u) + w(v)); values above the sum of positive weights mean
 * that player 0 wins.
 *
 * Strategies: player 1 plays a move that supports its credit; player 0's strategy on its region is
 * computed by a second run on that region (see dkz::player0_strategy), since the successor recorded at
 * the last lift can form a cycle that player 1 closes.
 */
class MSESolver : public ggg::solvers::Solver<graph::Graph, MSESolution> {
  public:
    MSESolution solve(const graph::Graph &graph) override;
    std::string get_name() const override { return "MSE (Mean payoff Solver using Energy games) Solver"; }
};

} // namespace mean_payoff
} // namespace ggg