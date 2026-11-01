#include "libggg/mean_payoff/solvers/msca.hpp"
#include "libggg/utils/dkz_energy.hpp"
#include "libggg/utils/logging.hpp"
#include <algorithm>
#include <chrono>
#include <cstdlib>
#include <iomanip>
#include <limits>
#include <sstream>
#include <vector>

namespace ggg {
namespace mean_payoff {

namespace {

using Clock = std::chrono::steady_clock;

double ms_since(Clock::time_point start) {
    return std::chrono::duration<double, std::milli>(Clock::now() - start).count();
}

std::string fmt_ms(double ms) {
    std::ostringstream s;
    s << std::fixed << std::setprecision(3) << ms;
    return s.str();
}

} // namespace

MSCASolution MSCASolver::solve(const graph::Graph &graph) {
    MSCASolution solution;
    const int n = static_cast<int>(boost::num_vertices(graph));
    LGG_DEBUG("MSCA solver starting with ", n, " vertices");
    if (n == 0)
        return solution;

    // Compact copy of the game (vertex indices 0..n-1).
    const auto index = boost::get(boost::vertex_index, graph);
    std::vector<graph::Vertex> vertex_of(n);
    std::vector<int> owner(n);
    std::vector<long long> weight(n);
    std::vector<std::vector<int>> succ(n);
    long long limit = 1; // MSE convention for infinite credits: sum of positive weights + 1
    for (const auto v : boost::make_iterator_range(boost::vertices(graph))) {
        const int i = static_cast<int>(index[v]);
        vertex_of[i] = v;
        owner[i] = graph[v].player;
        weight[i] = graph[v].weight;
        if (weight[i] > 0)
            limit += weight[i];
        for (const auto e : boost::make_iterator_range(boost::out_edges(v, graph)))
            succ[i].push_back(static_cast<int>(index[boost::target(e, graph)]));
    }

    // (A) energy game of player 1 with gain -w(v) on the moves leaving v.
    utils::dkz::EnergyArena a;
    a.n = n;
    a.energy_owned.resize(n);
    a.active.assign(n, 1);
    a.first.assign(n + 1, 0);
    for (int v = 0; v < n; ++v) {
        a.energy_owned[v] = owner[v] == 1;
        a.first[v] = a.target.size();
        for (int u : succ[v]) {
            a.target.push_back(u);
            a.gain.push_back(-weight[v]);
        }
    }
    a.first[n] = a.target.size();
    const utils::dkz::EnergyResult ra = utils::dkz::solve_energy(a);

    std::vector<char> wins1(n);
    for (int v = 0; v < n; ++v)
        wins1[v] = ra.credit[v] >= 0;

    // Player 1: a valid move into its region, cred(v) >= cred(u) + w(v).
    std::vector<int> strategy(n, -1);
    for (int v = 0; v < n; ++v)
        if (owner[v] == 1 && wins1[v])
            for (int u : succ[v])
                if (wins1[u] && ra.credit[v] >= ra.credit[u] + weight[v]) {
                    strategy[v] = u;
                    break;
                }

    // Player 0 on its region: second run with player 0 as energy player (see utils::dkz::player0_strategy).
    auto t2 = Clock::now();
    const std::string strategy_note = utils::dkz::player0_strategy(owner, weight, succ, wins1, strategy);
    const double strategy_ms = ms_since(t2);

    // Solution.
    for (int v = 0; v < n; ++v) {
        const auto vd = vertex_of[v];
        solution.set_winning_player(vd, wins1[v] ? 1 : 0);
        solution.set_value(vd, wins1[v] ? ra.credit[v] : limit);
        if (strategy[v] >= 0)
            solution.set_strategy(vd, vertex_of[strategy[v]]);
    }

    solution.set_statistic("preprocessing_ms", fmt_ms(ra.preprocess_ms));
    solution.set_statistic("solving_ms", fmt_ms(ra.solve_ms));
    solution.set_statistic("strategy_player0_ms", fmt_ms(strategy_ms));
    solution.set_statistic("preprocessing", ra.reduction.cycle_search_skipped
                                                ? "skipped (no negative opponent cycle possible)"
                                                : "performed (" + std::to_string(ra.reduction.sccs_checked) + " components searched)");
    solution.set_statistic("removed_vertices", std::to_string(ra.reduction.removed));
    solution.set_statistic("scaling_levels", std::to_string(ra.solver.scaling_levels));
    solution.set_statistic("unit_updates", std::to_string(ra.solver.unit_updates));
    solution.set_statistic("delta_lifts", std::to_string(ra.solver.delta_lifts));
    solution.set_statistic("strategy_player0", strategy_note);

    LGG_TRACE("MSCA: ", ra.solver.unit_updates, " unit updates, ", ra.solver.delta_lifts, " delta lifts");
    return solution;
}

} // namespace mean_payoff
} // namespace ggg