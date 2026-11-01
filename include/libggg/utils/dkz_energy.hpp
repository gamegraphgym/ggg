#pragma once

#include <algorithm>
#include <chrono>
#include <cstddef>
#include <cstdlib>
#include <limits>
#include <stdexcept>
#include <string>
#include <vector>

namespace ggg {
namespace utils {

/**
 * @brief Energy games solved with the Dorfman/Kaplan/Zwick algorithm (shared library code).
 *
 * Used by the mean-payoff solvers (MSCA for solving, MSE and MSCA for player-0 strategies) and meant
 * for any solver that needs exact energy credits. Header-only building blocks working on a compact
 * copy of the game (independent of the Boost graph type):
 *  - EnergyArena: a compact (CSR) energy game with integer gains on edges;
 *  - losing_opponent_vertices(): the preprocessing of @cite DBLP:conf/icalp/DorfmanKZ19 (Sec. 2.2),
 *    i.e. the opponent vertices that can reach a negative cycle without leaving the opponent's vertices;
 *  - finite_game(): the finite game of the same section (sink with a 0 self-loop, escape edges of
 *    gain -2nW from every energy-player vertex);
 *  - EnergySolver: COMPUTE-ENERGY / UPDATE-ENERGY / UPDATE / DELTA with the corrections of
 *    Austin and Dell'Erba @cite DBLP:journals/corr/abs-2310-04130.
 *
 * Conventions (those of DKZ): the energy player E owns `energy_owned` vertices; a potential f is
 * feasible if f(v) + gain(v,u) >= f(u) for some edge (v E-owned) / for all edges (v opponent-owned);
 * the least feasible potential is the minimal initial credit of E (infinite where E loses).
 */
namespace dkz {

struct EnergyArena {
    int n = 0;                      ///< number of vertices (0..n-1)
    std::vector<char> energy_owned; ///< 1 if owned by the energy player
    std::vector<char> active;       ///< 0 for vertices removed by the preprocessing
    std::vector<std::size_t> first; ///< CSR offsets, size n+1
    std::vector<int> target;        ///< CSR targets
    std::vector<long long> gain;    ///< CSR gains

    std::size_t edges() const { return target.size(); }
};

struct ReductionStats {
    std::size_t negative_opponent_edges = 0; ///< negative gains between two opponent vertices
    std::size_t sccs_checked = 0;            ///< opponent SCCs searched for a negative cycle
    std::size_t removed = 0;                 ///< opponent vertices removed (losing for E)
    bool cycle_search_skipped = false;       ///< precheck: no negative opponent edge, nothing to search
};

/**
 * @brief Opponent vertices that can reach a negative cycle while staying among opponent vertices.
 *
 * Precheck: a negative opponent cycle needs a negative gain on an edge between opponent vertices; if
 * there is none the search is skipped (O(m)). Otherwise the opponent subgraph is split into SCCs and a
 * Bellman-Ford search is run only inside the SCCs that contain a negative internal edge; the result is
 * closed backwards inside the opponent subgraph.
 */
inline std::vector<char> losing_opponent_vertices(const EnergyArena &a, ReductionStats &stats) {
    const int n = a.n;
    std::vector<char> removed(n, 0);
    auto opp = [&](int v) { return !a.energy_owned[v]; };

    for (int v = 0; v < n; ++v)
        if (opp(v))
            for (std::size_t e = a.first[v]; e < a.first[v + 1]; ++e)
                if (opp(a.target[e]) && a.gain[e] < 0)
                    ++stats.negative_opponent_edges;
    if (stats.negative_opponent_edges == 0) {
        stats.cycle_search_skipped = true;
        return removed;
    }

    // Iterative Tarjan on the opponent subgraph.
    std::vector<int> index(n, -1), low(n, 0), comp(n, -1), stack;
    std::vector<char> on_stack(n, 0);
    int counter = 0, ncomp = 0;
    struct Frame {
        int v;
        std::size_t e;
    };
    std::vector<Frame> call;
    for (int root = 0; root < n; ++root) {
        if (!opp(root) || index[root] >= 0)
            continue;
        call.push_back({root, a.first[root]});
        index[root] = low[root] = counter++;
        stack.push_back(root);
        on_stack[root] = 1;
        while (!call.empty()) {
            Frame &fr = call.back();
            const int v = fr.v;
            if (fr.e < a.first[v + 1]) {
                const int u = a.target[fr.e++];
                if (!opp(u))
                    continue;
                if (index[u] < 0) {
                    index[u] = low[u] = counter++;
                    stack.push_back(u);
                    on_stack[u] = 1;
                    call.push_back({u, a.first[u]});
                } else if (on_stack[u]) {
                    low[v] = std::min(low[v], index[u]);
                }
            } else {
                if (low[v] == index[v]) {
                    int u;
                    do {
                        u = stack.back();
                        stack.pop_back();
                        on_stack[u] = 0;
                        comp[u] = ncomp;
                    } while (u != v);
                    ++ncomp;
                }
                call.pop_back();
                if (!call.empty())
                    low[call.back().v] = std::min(low[call.back().v], low[v]);
            }
        }
    }

    // Group vertices by component and test the components with a negative internal edge.
    std::vector<std::vector<int>> members(ncomp);
    for (int v = 0; v < n; ++v)
        if (opp(v))
            members[comp[v]].push_back(v);
    std::vector<long long> dist(n, 0);
    for (int c = 0; c < ncomp; ++c) {
        const auto &mem = members[c];
        bool has_negative = false;
        for (int v : mem)
            for (std::size_t e = a.first[v]; e < a.first[v + 1]; ++e)
                if (comp[a.target[e]] == c && opp(a.target[e]) && a.gain[e] < 0)
                    has_negative = true;
        if (!has_negative)
            continue;
        ++stats.sccs_checked;
        for (int v : mem)
            dist[v] = 0;
        bool changed = true;
        for (std::size_t round = 0; round <= mem.size() && changed; ++round) {
            changed = false;
            for (int v : mem)
                for (std::size_t e = a.first[v]; e < a.first[v + 1]; ++e) {
                    const int u = a.target[e];
                    if (opp(u) && comp[u] == c && dist[v] + a.gain[e] < dist[u]) {
                        dist[u] = dist[v] + a.gain[e];
                        changed = true;
                    }
                }
        }
        if (changed) // still relaxing after |C|+1 rounds: the component contains a negative cycle
            for (int v : mem)
                removed[v] = 1;
    }

    // Backward closure inside the opponent subgraph.
    std::vector<std::vector<int>> pred(n);
    for (int v = 0; v < n; ++v)
        if (opp(v))
            for (std::size_t e = a.first[v]; e < a.first[v + 1]; ++e)
                if (opp(a.target[e]))
                    pred[a.target[e]].push_back(v);
    std::vector<int> work;
    for (int v = 0; v < n; ++v)
        if (removed[v])
            work.push_back(v);
    while (!work.empty()) {
        const int u = work.back();
        work.pop_back();
        for (int v : pred[u])
            if (!removed[v]) {
                removed[v] = 1;
                work.push_back(v);
            }
    }
    for (int v = 0; v < n; ++v)
        stats.removed += removed[v];
    return removed;
}

/**
 * @brief Finite game of DKZ Sec. 2.2: removed vertices become inactive, a sink s = n is added
 * (energy-owned, 0 self-loop) and every active energy vertex gets an escape edge to s of gain
 * -2 * n_bound * W. Vertex indices of the input are preserved.
 */
inline EnergyArena finite_game(const EnergyArena &a, const std::vector<char> &removed, long long n_bound,
                               long long w) {
    EnergyArena g;
    g.n = a.n + 1;
    g.energy_owned = a.energy_owned;
    g.energy_owned.push_back(1);
    g.active.assign(g.n, 1);
    g.first.assign(g.n + 1, 0);
    for (int v = 0; v < a.n; ++v) {
        g.first[v] = g.target.size();
        if (removed[v]) {
            g.active[v] = 0;
            continue;
        }
        for (std::size_t e = a.first[v]; e < a.first[v + 1]; ++e)
            if (!removed[a.target[e]]) {
                g.target.push_back(a.target[e]);
                g.gain.push_back(a.gain[e]);
            }
        if (a.energy_owned[v]) {
            g.target.push_back(a.n);
            g.gain.push_back(-2 * n_bound * w);
        }
        if (g.first[v] == g.target.size())
            throw std::logic_error("DKZ reduction: active vertex without moves");
    }
    g.first[a.n] = g.target.size();
    g.target.push_back(a.n);
    g.gain.push_back(0);
    g.first[g.n] = g.target.size();
    return g;
}

struct SolverStats {
    std::size_t scaling_levels = 0;
    std::size_t unit_updates = 0;
    std::size_t delta_lifts = 0;
};

/**
 * @brief COMPUTE-ENERGY with the corrections of arXiv:2310.04130 and two further ones:
 *  (i) UPDATE keeps a vertex in L while it is still invalid (Lemma 1: u in L iff u invalid);
 *  (ii) a self-loop does not change its modified weight when f(u) changes, so UPDATE skips it.
 * The count of valid edges is refreshed after every Delta-lift on the vertices whose edges changed
 * (those of B and their predecessors), which is equivalent to the errata's recount of all counters.
 */
class EnergySolver {
  public:
    explicit EnergySolver(const EnergyArena &g) : g_(g) {
        pred_first_.assign(g.n + 1, 0);
        for (int v = 0; v < g.n; ++v)
            for (std::size_t e = g.first[v]; e < g.first[v + 1]; ++e)
                ++pred_first_[g.target[e] + 1];
        for (int v = 0; v < g.n; ++v)
            pred_first_[v + 1] += pred_first_[v];
        pred_src_.resize(g.edges());
        pred_edge_.resize(g.edges());
        std::vector<std::size_t> fill(pred_first_.begin(), pred_first_.end() - 1);
        for (int v = 0; v < g.n; ++v)
            for (std::size_t e = g.first[v]; e < g.first[v + 1]; ++e) {
                const std::size_t k = fill[g.target[e]]++;
                pred_src_[k] = v;
                pred_edge_[k] = e;
            }
    }

    /// Least feasible potential of the finite game.
    std::vector<long long> solve() {
        // Weight levels: w_0 = gains, w_{i+1} = ceil(w_i / 2), until all are non-negative.
        std::vector<std::vector<long long>> levels{g_.gain};
        while (std::any_of(levels.back().begin(), levels.back().end(), [](long long x) { return x < 0; })) {
            std::vector<long long> next(levels.back().size());
            for (std::size_t e = 0; e < next.size(); ++e)
                next[e] = ceil_half(levels.back()[e]);
            levels.push_back(std::move(next));
        }
        stats.scaling_levels = levels.size() - 1;
        f_.assign(g_.n, 0);
        for (std::size_t k = levels.size() - 1; k-- > 0;) {
            const auto &target_w = levels[k];
            w_ = levels[k + 1];
            for (auto &x : f_)
                x *= 2;
            for (auto &x : w_)
                x *= 2;
            for (int v = 0; v < g_.n; ++v) {
                if (!g_.active[v])
                    continue;
                for (std::size_t e = g_.first[v]; e < g_.first[v + 1]; ++e)
                    if (w_[e] > target_w[e])
                        --w_[e];
                update_energy(v);
            }
        }
        return f_;
    }

    SolverStats stats;

  private:
    const EnergyArena &g_;
    std::vector<std::size_t> pred_first_, pred_edge_;
    std::vector<int> pred_src_;
    std::vector<long long> f_, w_;
    std::vector<int> count_;
    std::vector<char> in_l_, in_b_;
    std::vector<int> l_list_, b_list_;

    static long long ceil_half(long long x) { return x >= 0 ? (x + 1) / 2 : -((-x) / 2); }

    long long wf(std::size_t e, int src) const { return w_[e] + f_[src] - f_[g_.target[e]]; }

    bool valid(int v) const {
        if (g_.energy_owned[v]) {
            for (std::size_t e = g_.first[v]; e < g_.first[v + 1]; ++e)
                if (wf(e, v) >= 0)
                    return true;
            return false;
        }
        for (std::size_t e = g_.first[v]; e < g_.first[v + 1]; ++e)
            if (wf(e, v) < 0)
                return false;
        return true;
    }

    void recount(int v) {
        int c = 0;
        for (std::size_t e = g_.first[v]; e < g_.first[v + 1]; ++e)
            if (wf(e, v) >= 0)
                ++c;
        count_[v] = c;
    }

    void add_l(int v) {
        if (!in_l_[v]) {
            in_l_[v] = 1;
            l_list_.push_back(v);
        }
    }
    void add_b(int v) {
        if (!in_b_[v]) {
            in_b_[v] = 1;
            b_list_.push_back(v);
        }
    }

    void update(int u) {
        in_l_[u] = 0;
        ++f_[u];
        ++stats.unit_updates;
        bool still_invalid;
        if (g_.energy_owned[u]) {
            recount(u);
            still_invalid = count_[u] == 0;
        } else {
            still_invalid = !valid(u);
        }
        if (still_invalid) {
            add_l(u);
            add_b(u);
        }
        for (std::size_t k = pred_first_[u]; k < pred_first_[u + 1]; ++k) {
            const int p = pred_src_[k];
            if (p == u || !g_.active[p])
                continue;
            const long long x = wf(pred_edge_[k], p);
            if (x >= 0)
                continue;
            if (g_.energy_owned[p]) {
                if (x == -1 && --count_[p] == 0) {
                    add_l(p);
                    add_b(p);
                }
            } else {
                add_l(p);
                add_b(p);
            }
        }
    }

    long long delta() const {
        const long long inf = std::numeric_limits<long long>::max();
        long long p1 = inf, p2 = inf, p3 = inf;
        for (int u : b_list_) {
            if (g_.energy_owned[u])
                for (std::size_t e = g_.first[u]; e < g_.first[u + 1]; ++e)
                    if (!in_b_[g_.target[e]])
                        p1 = std::min(p1, -wf(e, u));
            for (std::size_t k = pred_first_[u]; k < pred_first_[u + 1]; ++k) {
                const int p = pred_src_[k];
                if (in_b_[p] || !g_.active[p])
                    continue;
                if (!g_.energy_owned[p]) {
                    p3 = std::min(p3, wf(pred_edge_[k], p));
                } else {
                    bool only_through_b = true;
                    long long gamma = std::numeric_limits<long long>::min();
                    for (std::size_t e = g_.first[p]; e < g_.first[p + 1]; ++e) {
                        if (in_b_[g_.target[e]])
                            gamma = std::max(gamma, wf(e, p));
                        else if (wf(e, p) >= 0)
                            only_through_b = false;
                    }
                    if (only_through_b)
                        p2 = std::min(p2, gamma);
                }
            }
        }
        return std::min({p1, p2, p3});
    }

    void update_energy(int v) {
        if (count_.empty()) {
            count_.assign(g_.n, 0);
            in_l_.assign(g_.n, 0);
            in_b_.assign(g_.n, 0);
        }
        if (valid(v))
            return;
        for (int u = 0; u < g_.n; ++u)
            if (g_.active[u] && g_.energy_owned[u])
                recount(u);
        l_list_.clear();
        add_l(v);
        while (true) {
            // L = {v}?
            bool only_v = in_l_[v];
            for (int u : l_list_)
                if (in_l_[u] && u != v)
                    only_v = false;
            if (!only_v)
                break;
            for (int u : b_list_)
                in_b_[u] = 0;
            b_list_.clear();
            add_b(v);
            l_list_.assign(1, v);
            update(v);
            // process L \ {v}
            for (std::size_t i = 0; i < l_list_.size(); ++i) {
                const int u = l_list_[i];
                if (u != v && in_l_[u]) {
                    update(u);
                    i = static_cast<std::size_t>(-1); // restart scan: L may have grown or changed
                    compact_l(v);
                }
            }
            if (in_l_[v]) { // Delta only while v is invalid (errata)
                const long long d = delta();
                if (d == std::numeric_limits<long long>::max())
                    throw std::logic_error("DKZ: unbounded Delta (finite game expected)");
                if (d < 0)
                    throw std::logic_error("DKZ: negative Delta");
                if (d > 0) {
                    for (int u : b_list_)
                        f_[u] += d;
                    ++stats.delta_lifts;
                    // counters of the vertices whose edges changed: B and its predecessors
                    for (int u : b_list_) {
                        if (g_.energy_owned[u])
                            recount(u);
                        for (std::size_t k = pred_first_[u]; k < pred_first_[u + 1]; ++k) {
                            const int p = pred_src_[k];
                            if (g_.active[p] && g_.energy_owned[p] && !in_b_[p])
                                recount(p);
                        }
                    }
                }
                if (valid(v)) // errata: drop v once it is valid
                    in_l_[v] = 0;
            }
            compact_l(v);
        }
        for (int u : l_list_)
            in_l_[u] = 0;
        l_list_.clear();
        for (int u : b_list_)
            in_b_[u] = 0;
        b_list_.clear();
    }

    void compact_l(int v) {
        std::size_t k = 0;
        for (int u : l_list_)
            if (in_l_[u])
                l_list_[k++] = u;
        l_list_.resize(k);
        (void)v;
    }
};

/// Credits of the energy player (-1 where infinite), with statistics and timings (ms).
struct EnergyResult {
    std::vector<long long> credit;
    ReductionStats reduction;
    SolverStats solver;
    double preprocess_ms = 0;
    double solve_ms = 0;
};

/**
 * @brief Exact credits of the energy player of `arena`: preprocessing, finite game, COMPUTE-ENERGY,
 * and the threshold of DKZ Lemma 2.2 (credits >= nW in the finite game are infinite).
 */
inline EnergyResult solve_energy(const EnergyArena &arena) {
    using Clock = std::chrono::steady_clock;
    auto ms_since = [](Clock::time_point t) { return std::chrono::duration<double, std::milli>(Clock::now() - t).count(); };
    EnergyResult r;
    long long w = 1;
    for (long long x : arena.gain)
        w = std::max(w, std::llabs(x));
    const long long n = std::max(1, arena.n);
    if (w > std::numeric_limits<long long>::max() / (8 * n))
        throw std::overflow_error("DKZ: 2nW does not fit in 64 bits");

    auto t0 = Clock::now();
    const auto removed = losing_opponent_vertices(arena, r.reduction);
    const auto finite = finite_game(arena, removed, n, w);
    r.preprocess_ms = ms_since(t0);

    auto t1 = Clock::now();
    EnergySolver solver(finite);
    const auto f = solver.solve();
    r.solve_ms = ms_since(t1);
    r.solver = solver.stats;

    r.credit.assign(arena.n, -1);
    for (int v = 0; v < arena.n; ++v)
        if (!removed[v] && f[v] < n * w)
            r.credit[v] = f[v];
    return r;
}

/**
 * @brief Winning strategy of player 0 on its region of a mean-payoff game (convention of ggg::mean_payoff).
 *
 * The game has vertex weights `weight`, owners `owner` (0 or 1) and successors `succ`; `wins1[v]` tells
 * whether player 1 wins v (finite credit). On X = {v : !wins1[v]} player 0 can keep the mean of w above 0,
 * i.e. at least 1/n; with gains (n+1) w(v) - 1 this becomes an energy condition for player 0, which is
 * solved on the subgame X. A valid move of that solution is a winning move. Entries of `strategy` for
 * player-0 vertices of X are overwritten; the return value describes the outcome.
 */
inline std::string player0_strategy(const std::vector<int> &owner, const std::vector<long long> &weight,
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
    const auto nx = static_cast<long long>(x_vertices.size());
    const long long scale = n + 1;
    if (w > std::numeric_limits<long long>::max() / (16 * scale * std::max(1LL, nx)))
        return "skipped (weights too large for 64-bit arithmetic)";
    EnergyArena b;
    b.n = static_cast<int>(nx);
    b.energy_owned.resize(nx);
    b.active.assign(nx, 1);
    b.first.assign(nx + 1, 0);
    for (int i = 0; i < b.n; ++i) {
        const int v = x_vertices[i];
        b.energy_owned[i] = owner[v] == 0;
        b.first[i] = b.target.size();
        for (int u : succ[v])
            if (!wins1[u]) {
                b.target.push_back(x_index[u]);
                b.gain.push_back(scale * weight[v] - 1);
            }
    }
    b.first[nx] = b.target.size();
    const EnergyResult rb = solve_energy(b);
    std::string note = "computed";
    for (int i = 0; i < b.n; ++i) {
        const int v = x_vertices[i];
        if (rb.credit[i] < 0) {
            note = "incomplete (unexpected loss in the strategy game)";
            continue;
        }
        if (owner[v] != 0)
            continue;
        for (std::size_t e = b.first[i]; e < b.first[i + 1]; ++e) {
            const int j = b.target[e];
            if (rb.credit[j] >= 0 && rb.credit[i] + b.gain[e] >= rb.credit[j]) {
                strategy[v] = x_vertices[j];
                break;
            }
        }
    }
    return note;
}

} // namespace dkz
} // namespace utils
} // namespace ggg
