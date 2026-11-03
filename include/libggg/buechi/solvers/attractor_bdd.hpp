#pragma once

#include "libggg/arena/sylvan_options.hpp"
#include "libggg/parity/graph.hpp"
#include "libggg/solutions/statistics.hpp"
#include "libggg/solvers/solver.hpp"
#include <string>

namespace ggg {
namespace buechi {

/**
 * @brief Iterative attractor algorithm for Büchi games on the symbolic (BDD) arena
 *
 * attractor_buechi() (attractor_arena.hpp) instantiated with
 * arena::SymbolicArena; needs the CMake option GGG_SYMBOLIC. solve() starts
 * a Sylvan session and, inside it, builds the explicit arena, encodes it
 * and the priority-1 vertices as BDDs, solves, and enumerates the regions
 * and a positional strategy; all of that is part of the solve time.
 * Statistics: those of attractor_buechi() (BuechiStatistics).
 *
 * Time O(n) rounds of two attractors, each at most n + 1 cpre steps, every
 * step polynomial in the sizes of the BDDs; encoding and output O((n + m) log n).
 */
class AttractorBddSolver
    : public ggg::solvers::Solver<ggg::parity::graph::Graph,
                                  ggg::solutions::WithStatistics<ggg::solutions::RSSolution<ggg::parity::graph::Graph>>>,
      public arena::SylvanOptions {
  public:
    using Solution = ggg::solutions::WithStatistics<ggg::solutions::RSSolution<ggg::parity::graph::Graph>>;
    Solution solve(const ggg::parity::graph::Graph &graph) override;
    std::string get_name() const override { return "Buechi Game Solver (Iterative Attractor Algorithm, BDD arena)"; }
};

} // namespace buechi
} // namespace ggg
