#pragma once

#include "libggg/arena/round_explicit.hpp"
#include "libggg/arena/sylvan_options.hpp"
#include "libggg/arena/sylvan_session.hpp"
#include "libggg/graphs/priority_utilities.hpp"
#include "libggg/parity/aiger_game.hpp"
#include "libggg/parity/hoa_game.hpp"
#include "libggg/solutions/concepts.hpp"
#include "libggg/solutions/isolution.hpp"
#include "libggg/solutions/statistics.hpp"
#include <boost/graph/graph_traits.hpp>
#include <algorithm>
#include <cassert>
#include <type_traits>

namespace ggg {
namespace parity {

/**
 * @brief An explicit parity solver that also solves AIGER and extended-HOA games, by expanding them
 *
 * For a graph it is @p Solver. For a circuit or an automaton it builds the round game as
 * RecursiveBddParitySolver does (aiger::make_game(), hoa::make_game()), expands it into a graph with
 * arena::expand(), compresses its priorities and solves it with @p Solver. The solution is the winner of the
 * expanded game's vertex "init": 0 if and only if the game is realizable. Its statistics are @p Solver's, plus
 * expanded_vertices and expanded_edges. Needs the CMake option GGG_SYMBOLIC; the option --bdd-memory caps the
 * Sylvan session in which the game is built and expanded.
 *
 * Time and space: those of arena::expand(), then those of @p Solver on the expanded game.
 *
 * @tparam Solver An explicit solver of graph::Graph without options of its own.
 */
template <typename Solver>
class ExpandingSolver : public Solver, public arena::SylvanOptions {
  public:
    using InitialSolution = solutions::WithStatistics<solutions::ISolution>;
    using Solver::solve;

    /// @param circuit Must pass aiger::SafetyGameValidator.
    InitialSolution solve(const aiger::Circuit &circuit) {
        return solve_expanded([&circuit] { return aiger::make_game(circuit); });
    }

    /// @param automaton Must pass hoa::GameValidator.
    InitialSolution solve(const hoa::Automaton &automaton) {
        return solve_expanded([&automaton] { return hoa::make_game(automaton); });
    }

  private:
    template <typename Build>
    InitialSolution solve_expanded(Build build) {
        graph::Graph graph;
        const arena::SylvanSession session(bdd_memory_mib());
        session.run([&] { graph = arena::expand(build()); });
        graphs::priority_utilities::compress_priorities(graph);
        const auto [begin, end] = boost::vertices(graph);
        const auto init = std::find_if(begin, end, [&graph](auto v) { return graph[v].name == "init"; });
        assert(init != end && "arena::expand() always adds the vertex init");
        const auto solution = Solver::solve(graph);
        InitialSolution result;
        result.winner = solution.get_winning_player(*init);
        if constexpr (solutions::HasStatistics<std::decay_t<decltype(solution)>>) {
            for (const auto &[key, value] : solution.get_statistics()) {
                result.set_statistic(key, value);
            }
        }
        result.set_statistic("expanded_vertices", boost::num_vertices(graph));
        result.set_statistic("expanded_edges", boost::num_edges(graph));
        return result;
    }
};

} // namespace parity
} // namespace ggg
