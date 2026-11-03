#pragma once

#include "libggg/arena/sylvan_options.hpp"
#include "libggg/parity/graph.hpp"
#include "libggg/solvers/solver.hpp"
#include <string>

namespace ggg {
namespace parity {

/**
 * @brief Zielonka's recursive algorithm on the symbolic (BDD) arena
 *
 * zielonka() (recursive_arena.hpp) instantiated with arena::SymbolicArena;
 * needs the CMake option GGG_SYMBOLIC. solve() starts a Sylvan session and,
 * inside it, builds the explicit arena, encodes it as BDDs with one set per
 * priority, solves, and enumerates the regions and a positional strategy;
 * all of that is part of the solve time.
 *
 * Time O(m n^d) set operations for d priorities, each polynomial in the
 * sizes of the BDDs; encoding and output O((n + m) log n).
 */
class RecursiveBddParitySolver : public ggg::solvers::Solver<graph::Graph, ggg::solutions::RSSolution<graph::Graph>>,
                                 public arena::SylvanOptions {
  public:
    using Solution = ggg::solutions::RSSolution<graph::Graph>;
    Solution solve(const graph::Graph &graph) override;
    std::string get_name() const override { return "Recursive Parity Game Solver (BDD arena)"; }
};

} // namespace parity
} // namespace ggg
