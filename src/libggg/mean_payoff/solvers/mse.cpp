#include "libggg/mean_payoff/solvers/mse.hpp"
#include "libggg/utils/logging.hpp"
#include <algorithm>
#include <chrono>
#include <cstdlib>
#include <iomanip>
#include <limits>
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

/// Small energy progress measures with support counters: the costs, which reach `limit` (the sum of the positive
/// weights plus 1) exactly where player 0 wins; counts iterations and lifts.
std::vector<long long> sepm_costs(const std::vector<int> &owner, const std::vector<long long> &weight,
                                  const std::vector<std::vector<int>> &succ, const std::vector<std::vector<int>> &pred,
                                  long long &limit, long long &iterations, long long &lifts) {
    const int n = static_cast<int>(owner.size());
    limit = 0;
    std::vector<long long> cost(n, 0);
    std::vector<int> count(n, 0);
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
    return cost;
}

/**
 * Player 0's strategy on its region X = {v : !wins1[v]}: the same lifting on the dual game, with the owners swapped and
 * weights 1 - (n+1) w(v) on the moves inside X. A positive mean payoff is at least 1/n, so player 0, the energy player
 * of the dual game, wins all of X there; a move that supports its dual cost keeps every cycle positive, so it wins.
 * Player 0's vertices of X get their supporting move in `strategy` (the others keep theirs, -1); the return value
 * describes the outcome.
 */
std::string dual_player0_strategy(const std::vector<int> &owner, const std::vector<long long> &weight,
                                  const std::vector<std::vector<int>> &succ, const std::vector<char> &wins1,
                                  std::vector<int> &strategy) {
    const int n = static_cast<int>(owner.size());
    std::vector<int> x_index(n, -1), x_vertices;
    for (int v = 0; v < n; ++v)
        if (!wins1[v]) {
            x_index[v] = static_cast<int>(x_vertices.size());
            x_vertices.push_back(v);
        }
    if (x_vertices.empty())
        return "computed (empty region)";
    long long w = 1;
    for (long long x : weight)
        w = std::max(w, std::llabs(x));
    const int nx = static_cast<int>(x_vertices.size());
    const long long scale = n + 1LL;
    // The dual costs stay below its limit, at most nx ((n+1) W + 1) + 1, and a cost plus a weight below twice that.
    if (w > std::numeric_limits<long long>::max() / (4 * scale * nx))
        return "skipped (weights too large for 64-bit arithmetic)";
    std::vector<int> dual_owner(nx);
    std::vector<long long> dual_weight(nx);
    std::vector<std::vector<int>> dual_succ(nx), dual_pred(nx);
    for (int i = 0; i < nx; ++i) {
        const int v = x_vertices[i];
        dual_owner[i] = 1 - owner[v];
        dual_weight[i] = 1 - scale * weight[v];
        for (int u : succ[v])
            if (x_index[u] >= 0) {
                dual_succ[i].push_back(x_index[u]);
                dual_pred[x_index[u]].push_back(i);
            }
    }
    long long limit = 0, iterations = 0, lifts = 0;
    const auto cost = sepm_costs(dual_owner, dual_weight, dual_succ, dual_pred, limit, iterations, lifts);
    std::string note = "computed";
    for (int i = 0; i < nx; ++i) {
        if (cost[i] >= limit) {
            note = "incomplete (unexpected loss in the strategy game)";
            continue;
        }
        if (dual_owner[i] != 1)
            continue;
        for (int j : dual_succ[i])
            if (cost[j] < limit && cost[i] >= cost[j] + dual_weight[i]) {
                strategy[x_vertices[i]] = x_vertices[j];
                break;
            }
    }
    return note;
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
    const auto cost = sepm_costs(owner, weight, succ, pred, limit, iterations, lifts);
    const double solving_ms = ms_since(t0);

    // Player 1: a move supporting its credit.
    std::vector<int> strategy(n, -1);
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

    // Player 0 on its region: the same lifting on the dual game (the successor of the last lift is not a safe choice).
    auto t1 = Clock::now();
    const std::string strategy_note = dual_player0_strategy(owner, weight, succ, wins1, strategy);
    const double strategy_ms = ms_since(t1);

    for (int v = 0; v < n; ++v) {
        const auto vd = vertex_of[v];
        solution.set_winning_player(vd, wins1[v] ? 1 : 0);
        if (strategy[v] >= 0)
            solution.set_strategy(vd, vertex_of[strategy[v]]);
    }

    solution.set_statistic("iterations", std::to_string(iterations));
    solution.set_statistic("lifts", std::to_string(lifts));
    solution.set_statistic("solving_ms", fmt_ms(solving_ms));
    solution.set_statistic("strategy_player0_ms", fmt_ms(strategy_ms));
    solution.set_statistic("strategy_player0", strategy_note);
    return solution;
}

} // namespace mean_payoff
} // namespace ggg