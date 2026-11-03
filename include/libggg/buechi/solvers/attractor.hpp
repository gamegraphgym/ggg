
#pragma once

#include "libggg/parity/graph.hpp"
#include "libggg/solutions/statistics.hpp"
#include "libggg/solvers/solver.hpp"

namespace ggg {
namespace buechi {

/**
 * @brief Iterative attractor algorithm for Büchi games
 *
 * Solves Büchi games (player 1 wins if a vertex of priority 1 is visited
 * infinitely often) with the classical iterative attractor approach
 * @cite DBLP:conf/stacs/Thomas95, using the shared attractor
 * (graphs::player_utilities::compute_attractor) on shrinking subgames.
 * Each round removes the opponent's attractor of the vertices from which
 * accepting vertices cannot be forced; what remains is won by player 1.
 *
 * Time O(n * (n + m)): at most n rounds of two attractor computations,
 * each O(n + m) set operations. Space O(n + m).
 *
 * Statistics: `rounds` (of the main loop) and `attractors` (attractor computations).
 */
class AttractorSolver
    : public ggg::solvers::Solver<ggg::parity::graph::Graph,
                                  ggg::solutions::WithStatistics<ggg::solutions::RSSolution<ggg::parity::graph::Graph>>> {
  public:
    using Solution = ggg::solutions::WithStatistics<ggg::solutions::RSSolution<ggg::parity::graph::Graph>>;
    Solution solve(const ggg::parity::graph::Graph &graph) override;
    std::string get_name() const override { return "Buechi Game Solver (Iterative Attractor Algorithm)"; }
};

} // namespace buechi
} // namespace ggg
