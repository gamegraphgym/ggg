#pragma once

#include "libggg/arena/sylvan_options.hpp"
#include "libggg/parity/aiger.hpp"
#include "libggg/parity/graph.hpp"
#include "libggg/parity/hoa.hpp"
#include "libggg/solutions/isolution.hpp"
#include "libggg/solutions/statistics.hpp"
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
 * bit of the priority (arena::label_bits()), solves, and enumerates the
 * regions and a positional strategy; all of that is part of the solve time.
 *
 * Time O(m n^d) set operations for d priorities, each polynomial in the
 * sizes of the BDDs; each zielonka() call finds its top priority in O(log d)
 * set operations; encoding O((n + m + n log d) log n), output O((n + m) log n).
 *
 * It also solves a game given symbolically (an Input that is not a graph)
 * on an arena::RoundArena that never lists its vertices, and then gives
 * only the initial winner. Statistics, for every input: those of zielonka()
 * (ZielonkaStatistics).
 */
class RecursiveBddParitySolver
    : public ggg::solvers::Solver<graph::Graph, ggg::solutions::WithStatistics<ggg::solutions::RSSolution<graph::Graph>>>,
      public arena::SylvanOptions {
  public:
    using Solution = ggg::solutions::WithStatistics<ggg::solutions::RSSolution<graph::Graph>>;
    /// Solution for a game given symbolically: the initial winner and statistics.
    using InitialSolution = ggg::solutions::WithStatistics<ggg::solutions::ISolution>;
    Solution solve(const graph::Graph &graph) override;

    /**
     * @brief The initial winner of an AIGER safety game (SYNTCOMP): 0 if and only if @p circuit is realizable
     *
     * Builds the game as an arena::RoundArena (aiger::make_game()), which
     * has no transition relation, and runs Zielonka's algorithm on it
     * (arena::initial_winner()); all of that is part of the solve time.
     *
     * Time: one BDD operation per AND gate, then Zielonka on two
     * priorities: a constant number of attractors, each at most one step
     * per state of the 2^(L+1) states for L latches; each step is at most
     * two Compose and a few quantifications, polynomial in the sizes of
     * the BDDs. Space: the BDDs.
     *
     * @param circuit Must pass aiger::SafetyGameValidator.
     */
    InitialSolution solve(const aiger::Circuit &circuit);

    /**
     * @brief The initial winner of an extended-HOA parity game (SYNTCOMP): 0 if and only if the controller wins, that
     *        is, the specification is realizable
     *
     * Builds the game as an arena::RoundArena (hoa::make_game(), never
     * listing letters) and runs Zielonka's algorithm on it
     * (arena::initial_winner()); all of that is part of the solve time.
     *
     * Time: O(E + S) BDD operations to build the game from E edges and S
     * states, then Zielonka: O(m n^d) attractor steps for d priorities on
     * n = S P states (P priorities) and m = n 2^U rounds (U uncontrollable
     * APs), each polynomial in the sizes of the BDDs. Space: the BDDs.
     *
     * @param automaton Must pass hoa::GameValidator.
     * @throws graphs::GraphValidationError if @p automaton is not deterministic or not complete.
     */
    InitialSolution solve(const hoa::Automaton &automaton);

    std::string get_name() const override { return "Recursive Parity Game Solver (BDD arena)"; }
};

} // namespace parity
} // namespace ggg
