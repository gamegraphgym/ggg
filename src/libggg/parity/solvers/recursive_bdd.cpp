#include "libggg/parity/solvers/recursive_bdd.hpp"
#include "libggg/arena/round_game.hpp"
#include "libggg/arena/solution.hpp"
#include "libggg/arena/sylvan_session.hpp"
#include "libggg/arena/symbolic_arena.hpp"
#include "libggg/parity/aiger_game.hpp"
#include "libggg/parity/hoa_game.hpp"
#include "libggg/parity/solvers/recursive_arena.hpp"
#include "libggg/utils/logging.hpp"
#include <chrono>
#include <cstddef>

namespace ggg {
namespace parity {

namespace {

// The initial winner of the round game that build() returns, built and solved in a Sylvan session of memory_mib MiB.
template <typename Build>
RecursiveBddParitySolver::InitialSolution solve_round_game(std::size_t memory_mib, Build build) {
    const arena::SylvanSession session(memory_mib);
    RecursiveBddParitySolver::InitialSolution solution;
    session.run([&] {
        const auto ms_since = [](auto since) {
            return std::chrono::duration<double, std::milli>(std::chrono::steady_clock::now() - since).count();
        };
        const auto build_start = std::chrono::steady_clock::now();
        const auto game = build();
        LGG_INFO("Game built in ", ms_since(build_start), " ms");
        const auto solve_start = std::chrono::steady_clock::now();
        ZielonkaStatistics statistics;
        solution.winner = arena::initial_winner(game, &statistics);
        set_statistics(statistics, solution);
        LGG_INFO("Game solved (Zielonka) in ", ms_since(solve_start), " ms");
    });
    return solution;
}

} // namespace

RecursiveBddParitySolver::Solution RecursiveBddParitySolver::solve(const graph::Graph &graph) {
    const arena::SylvanSession session(bdd_memory_mib());
    Solution solution;
    session.run([&] {
        const arena::SymbolicArena game(arena::make_arena(graph));
        const auto priorities =
            arena::label_bits(game, arena::vertex_labels(graph, [](const auto &p) { return p.priority; }));
        auto strategy = game.empty_edges();
        ZielonkaStatistics statistics;
        const auto won = zielonka(game, priorities, game.full_set(), strategy, &statistics);
        solution = arena::make_rs_solution<Solution>(graph, won, strategy);
        set_statistics(statistics, solution);
    });
    return solution;
}

RecursiveBddParitySolver::InitialSolution RecursiveBddParitySolver::solve(const aiger::Circuit &circuit) {
    return solve_round_game(bdd_memory_mib(), [&] { return aiger::make_game(circuit); });
}

RecursiveBddParitySolver::InitialSolution RecursiveBddParitySolver::solve(const hoa::Automaton &automaton) {
    return solve_round_game(bdd_memory_mib(), [&] { return hoa::make_game(automaton); });
}

} // namespace parity
} // namespace ggg
