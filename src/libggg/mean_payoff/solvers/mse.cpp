#include "libggg/mean_payoff/solvers/mse.hpp"
#include "libggg/utils/dkz_energy.hpp"
#include "libggg/utils/logging.hpp"
#include <chrono>
#include <iomanip>
#include <queue>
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

MSESolution MSESolver::solve(const graph::Graph &graph) {
    MSESolution solution;
    const int n = static_cast<int>(boost::num_vertices(graph));
    LGG_DEBUG("Mean payoff MSE solver starting with ", n, " vertices");
    if (n == 0)
        return solution;

    // Compact copy of the game (vertex indices 0..n-1).
    const auto index = boost::get(boost::vertex_index, graph);
    std::vector<graph::Vertex> vertex_of(n);
    std::vector<int> owner(n);
    std::vector<long long> weight(n);
    std::vector<std::vector<int>> succ(n), pred(n);
    for (const auto v : boost::make_iterator_range(boost::vertices(graph))) {
        const int i = static_cast<int>(index[v]);
        vertex_of[i] = v;
        owner[i] = graph[v].player;
        weight[i] = graph[v].weight;
    }
    for (const auto v : boost::make_iterator_range(boost::vertices(graph)))
        for (const auto e : boost::make_iterator_range(boost::out_edges(v, graph))) {
            const int a = static_cast<int>(index[v]), b = static_cast<int>(index[boost::target(e, graph)]);
            succ[a].push_back(b);
            pred[b].push_back(a);
        }

    auto t0 = Clock::now();
    long long iterations = 0, lifts = 0, limit = 0;
    std::vector<long long> cost(n, 0);
    std::vector<int> count(n, 0), strategy(n, -1);
    std::queue<int> queue;
    std::vector<char> queued(n, 0);
    for (int v = 0; v < n; ++v) {
        if (weight[v] > 0) {
            queue.push(v);
            queued[v] = 1;
            limit += weight[v];
        } else if (owner[v] == 1) {
            count[v] = static_cast<int>(succ[v].size());
        }
    }
    limit += 1;

    // Main loop (unchanged algorithm, 64-bit values).
    while (!queue.empty()) {
        ++iterations;
        const int pos = queue.front();
        queue.pop();
        queued[pos] = 0;
        const long long old_cost = cost[pos];
        int best = -1;
        if (owner[pos] == 1) { // player 1 minimises
            for (int u : succ[pos]) {
                if (best == -1 || cost[best] > cost[u]) {
                    best = u;
                    count[pos] = 1;
                } else if (cost[best] == cost[u]) {
                    ++count[pos];
                }
            }
            if (cost[best] >= limit) {
                count[pos] = 0;
                ++lifts;
                cost[pos] = limit;
            } else {
                const long long sum = std::min(cost[best] + weight[pos], limit);
                if (cost[pos] < sum) {
                    ++lifts;
                    cost[pos] = sum;
                }
            }
        } else { // player 0 maximises
            for (int u : succ[pos])
                if (best == -1 || cost[best] < cost[u])
                    best = u;
            const long long sum = cost[best] >= limit ? limit : std::min(cost[best] + weight[pos], limit);
            if (cost[pos] < sum) {
                ++lifts;
                cost[pos] = sum;
            }
        }
        for (int p : pred[pos]) {
            if (!queued[p] && cost[p] < limit && (cost[pos] == limit || cost[p] < cost[pos] + weight[p])) {
                if (owner[p] == 1) {
                    if (cost[p] >= old_cost + weight[p])
                        --count[p];
                    if (count[p] <= 0) {
                        queue.push(p);
                        queued[p] = 1;
                    }
                } else {
                    queue.push(p);
                    queued[p] = 1;
                }
            }
        }
    }
    const double solving_ms = ms_since(t0);

    // Player 1: a move supporting its credit.
    std::vector<char> wins1(n);
    for (int v = 0; v < n; ++v)
        wins1[v] = cost[v] < limit;
    for (int v = 0; v < n; ++v)
        if (owner[v] == 1 && wins1[v])
            for (int u : succ[v])
                if (cost[u] < limit && cost[v] >= cost[u] + weight[v]) {
                    strategy[v] = u;
                    break;
                }

    // Player 0 on its region: second run (the successor of the last lift is not a safe choice).
    auto t1 = Clock::now();
    const std::string strategy_note = utils::dkz::player0_strategy(owner, weight, succ, wins1, strategy);
    const double strategy_ms = ms_since(t1);

    for (int v = 0; v < n; ++v) {
        const auto vd = vertex_of[v];
        solution.set_value(vd, cost[v]);
        solution.set_winning_player(vd, wins1[v] ? 1 : 0);
        if (strategy[v] >= 0)
            solution.set_strategy(vd, vertex_of[strategy[v]]);
    }

    solution.set_statistic("iterations", std::to_string(iterations));
    solution.set_statistic("lifts", std::to_string(lifts));
    solution.set_statistic("solving_ms", fmt_ms(solving_ms));
    solution.set_statistic("strategy_player0_ms", fmt_ms(strategy_ms));
    solution.set_statistic("strategy_player0", strategy_note);
    LGG_TRACE("Solved with ", iterations, " iterations, ", lifts, " lifts");
    return solution;
}

} // namespace mean_payoff
} // namespace ggg