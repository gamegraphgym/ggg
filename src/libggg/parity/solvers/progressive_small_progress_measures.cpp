#include "libggg/parity/solvers/progressive_small_progress_measures.hpp"
#include "libggg/graphs/priority_utilities.hpp"
#include <boost/graph/graph_traits.hpp>
#include <cassert>
#include <queue>
#include <vector>

namespace ggg {
namespace parity {

ProgressiveSmallProgressMeasuresSolver::Solution ProgressiveSmallProgressMeasuresSolver::solve(const graph::Graph &graph) {
    assert(graphs::priority_utilities::get_max_priority(graph) <= static_cast<int>(boost::num_vertices(graph)) &&
           "priorities must be compressed (see compress_priorities)");
    // Implementation moved from solvers/parity/progressive_small_progress_measures
    init(graph);

    for (int i = 0; i < k * boost::num_vertices(*pv); i++) {
        pms[i] = 0;
    }

    for (int i = 0; i < boost::num_vertices(*pv); i++) {
        strategy[i] = -1;
    }

    for (int i = 0; i < k; i++) {
        counts[i] = 0;
    }

    auto vertices = boost::vertices(*pv);
    for (auto vertex_it = vertices.first; vertex_it != vertices.second; ++vertex_it) {
        auto vertex = *vertex_it;
        int node = vertex_to_node(*pv, vertex);
        counts[(*pv)[vertex].priority]++;
    }

    for (int n = 0; n < boost::num_vertices(*pv); n++) {
        dirty[n] = 0;
    }

    lift_count = 0;

    for (int n = boost::num_vertices(*pv) - 1; n >= 0; n--) {
        if (lift(n, -1)) {
            auto vertex = node_to_vertex(*pv, n);
            const auto [in_edges_begin, in_edges_end] = boost::in_edges(vertex, *pv);
            for (auto edge_it = in_edges_begin; edge_it != in_edges_end; ++edge_it) {
                auto predecessor = boost::source(*edge_it, *pv);
                int from_node = vertex_to_node(*pv, predecessor);
                if (lift(from_node, n)) {
                    todo_push(from_node);
                }
            }
        }
    }

    int64_t last_update = 0;

    // Highest priority of each parity that occurs in the game.
    int max0 = -1, max1 = -1;
    for (int i = k - 1; i >= 0; i--) {
        if (counts[i] > 0) {
            int &max = (i & 1) ? max1 : max0;
            if (max == -1) {
                max = i;
            }
        }
    }

    int64_t rounds = 0;
    while (true) {
        ++rounds;
        while (!todo.empty()) {
            int n = todo_pop();
            auto vertex = node_to_vertex(*pv, n);

            const auto [in_edges_begin, in_edges_end] = boost::in_edges(vertex, *pv);
            for (auto edge_it = in_edges_begin; edge_it != in_edges_end; ++edge_it) {
                auto predecessor = boost::source(*edge_it, *pv);
                int from_node = vertex_to_node(*pv, predecessor);
                if (lift(from_node, n)) {
                    todo_push(from_node);
                }
            }

            if (last_update + 10 * boost::num_vertices(*pv) < lift_count) {
                last_update = lift_count;
                update(0);
                update(1);
            }
        }

        // Lifting has stopped: resolve vertices whose measures exceed the bounds.
        analyse_cycles(0, max0);
        analyse_cycles(1, max1);
        if (todo.empty()) {
            break;
        }
    }

    Solution solution;
    solution.set_statistic("lifts", lift_count);
    solution.set_statistic("rounds", rounds);

    for (auto vertex_it = vertices.first; vertex_it != vertices.second; ++vertex_it) {
        auto vertex = *vertex_it;
        int node = vertex_to_node(*pv, vertex);
        int *pm = pms.data() + k * node;

        assert((pm[0] == -1) != (pm[1] == -1)); // exactly one player wins each vertex

        int winner = pm[0] == -1 ? 0 : 1;
        solution.set_winning_player(vertex, winner);

        if ((*pv)[vertex].player == winner && strategy[node] != -1) {
            graph::Vertex strategy_vertex = node_to_vertex(*pv, strategy[node]);
            solution.set_strategy(vertex, strategy_vertex);
        }
    }

    return solution;
}

void ProgressiveSmallProgressMeasuresSolver::init(const graph::Graph &game) {
    pv = &game;
    k = graphs::priority_utilities::get_max_priority(game) + 1;
    if (k < 2)
        k = 2;

    int vertex_count = boost::num_vertices(game);
    pms.resize(k * vertex_count);
    strategy.resize(vertex_count);
    counts.resize(k);
    tmp.resize(k);
    best.resize(k);
    dirty.resize(vertex_count);
    unstable.resize(vertex_count);
}

bool ProgressiveSmallProgressMeasuresSolver::pm_less(int *a, int *b, int d, int pl) {
    if (b[pl] == -1)
        return a[pl] != -1;
    else if (a[pl] == -1)
        return false;

    const int start = ((k & 1) == pl) ? k - 2 : k - 1;
    for (int i = start; i >= d; i -= 2) {
        if (a[i] == b[i])
            continue;
        if (a[i] > counts[i] && b[i] > counts[i])
            return false;
        return a[i] < b[i];
    }
    return false;
}

void ProgressiveSmallProgressMeasuresSolver::pm_copy(int *dst, int *src, int pl) {
    for (int i = pl; i < k; i += 2) {
        dst[i] = src[i];
    }
}

void ProgressiveSmallProgressMeasuresSolver::prog(int *dst, int *src, int d, int pl) {
    if (src[pl] == -1) {
        dst[pl] = -1;
        return;
    }

    // No wrap-around: an entry may exceed counts[i] ("cycle measure"); pm_less then
    // treats such entries as equal, and analyse_cycles() resolves those vertices.
    int i = pl;
    for (; i < d; i += 2) {
        dst[i] = 0;
    }
    if (i == d) {
        dst[i] = src[i] + 1;
        i += 2;
    }
    for (; i < k; i += 2) {
        dst[i] = src[i];
    }
}

int ProgressiveSmallProgressMeasuresSolver::pm_cycles(int *a, int pl) {
    // Highest priority of parity pl at which the measure exceeds its bound, or -1.
    const int start = ((k & 1) == pl) ? k - 2 : k - 1;
    for (int i = start; i >= 0; i -= 2) {
        if (a[i] > counts[i]) {
            return i;
        }
    }
    return -1;
}

bool ProgressiveSmallProgressMeasuresSolver::canlift(int node, int pl) {
    int *pm = pms.data() + k * node;
    if (pm[pl] == -1)
        return false;

    auto vertex = node_to_vertex(*pv, node);
    const int d = (*pv)[vertex].priority;

    if ((*pv)[vertex].player == pl) {
        auto outgoing_edges = boost::out_edges(vertex, *pv);
        for (auto edge_it = outgoing_edges.first; edge_it != outgoing_edges.second; ++edge_it) {
            auto edge = *edge_it;
            auto to_vertex = boost::target(edge, *pv);
            int to_node = vertex_to_node(*pv, to_vertex);
            prog(tmp.data(), pms.data() + k * to_node, d, pl);
            if (pm_less(pm, tmp.data(), d, pl))
                return true;
        }
        return false;
    } else {
        int best_to = -1;
        auto outgoing_edges = boost::out_edges(vertex, *pv);
        for (auto edge_it = outgoing_edges.first; edge_it != outgoing_edges.second; ++edge_it) {
            auto edge = *edge_it;
            auto to_vertex = boost::target(edge, *pv);
            int to_node = vertex_to_node(*pv, to_vertex);
            prog(tmp.data(), pms.data() + k * to_node, d, pl);
            if (best_to == -1 || pm_less(tmp.data(), best.data(), d, pl)) {
                for (int i = 0; i < k; i++) {
                    best[i] = tmp[i];
                }
                best_to = to_node;
            }
        }
        if (best_to == -1)
            return false;
        return pm_less(pm, best.data(), d, pl);
    }
}

bool ProgressiveSmallProgressMeasuresSolver::lift(int node, int target) {
    int *pm = pms.data() + k * node;
    if (pm[0] == -1 && pm[1] == -1)
        return false;

    auto vertex = node_to_vertex(*pv, node);
    const int pl_max = (*pv)[vertex].player;
    const int pl_min = 1 - pl_max;
    const int d = (*pv)[vertex].priority;

    int best_ch0 = -1, best_ch1 = -1;

    if (pm[pl_max] != -1) {
        if (target != -1) {
            prog(tmp.data(), pms.data() + k * target, d, pl_max);
            if (pm_less(pm, tmp.data(), d, pl_max)) {
                pm_copy(pm, tmp.data(), pl_max);
                if (pl_max)
                    best_ch1 = target;
                else
                    best_ch0 = target;
            }
        } else {
            auto outgoing_edges = boost::out_edges(vertex, *pv);
            for (auto edge_it = outgoing_edges.first; edge_it != outgoing_edges.second; ++edge_it) {
                auto edge = *edge_it;
                auto to_vertex = boost::target(edge, *pv);
                int to_node = vertex_to_node(*pv, to_vertex);
                prog(tmp.data(), pms.data() + k * to_node, d, pl_max);
                if (pm_less(pm, tmp.data(), d, pl_max)) {
                    pm_copy(pm, tmp.data(), pl_max);
                    if (pl_max)
                        best_ch1 = to_node;
                    else
                        best_ch0 = to_node;
                }
            }
        }
    }

    if (pm[pl_min] != -1 && (target == -1 || target == strategy[node])) {
        int best_to = -1;
        auto outgoing_edges = boost::out_edges(vertex, *pv);
        for (auto edge_it = outgoing_edges.first; edge_it != outgoing_edges.second; ++edge_it) {
            auto edge = *edge_it;
            auto to_vertex = boost::target(edge, *pv);
            int to_node = vertex_to_node(*pv, to_vertex);
            prog(tmp.data(), pms.data() + k * to_node, d, pl_min);
            if (best_to == -1 || pm_less(tmp.data(), best.data(), d, pl_min)) {
                for (int i = 0; i < k; i++) {
                    best[i] = tmp[i];
                }
                best_to = to_node;
            }
        }

        strategy[node] = best_to;

        if (pm_less(pm, best.data(), d, pl_min)) {
            pm_copy(pm, best.data(), pl_min);
            if (pl_min)
                best_ch1 = best_to;
            else
                best_ch0 = best_to;
        }
    }

    if (best_ch0 != -1 || best_ch1 != -1) {
        lift_count++;
        return true;
    }

    return false;
}

void ProgressiveSmallProgressMeasuresSolver::update(int pl) {
    std::queue<int> q;

    for (int i = 0; i < boost::num_vertices(*pv); i++) {
        unstable[i] = 0;
        if (pms[k * i + pl] == -1 || canlift(i, pl) || pm_cycles(pms.data() + k * i, pl) != -1) {
            unstable[i] = 1;
            q.push(i);
        }
    }

    while (!q.empty()) {
        int n = q.front();
        q.pop();
        auto vertex = node_to_vertex(*pv, n);

        const auto [in_edges_begin, in_edges_end] = boost::in_edges(vertex, *pv);
        for (auto edge_it = in_edges_begin; edge_it != in_edges_end; ++edge_it) {
            auto other_vertex = boost::source(*edge_it, *pv);
            int m = vertex_to_node(*pv, other_vertex);
            if (unstable[m])
                continue;

            if ((*pv)[other_vertex].player != pl) {
                int best_to = -1;
                const int d = (*pv)[other_vertex].priority;
                auto out_edges = boost::out_edges(other_vertex, *pv);

                for (auto out_it = out_edges.first; out_it != out_edges.second; ++out_it) {
                    auto out_edge = *out_it;
                    auto to_vertex = boost::target(out_edge, *pv);
                    int to_node = vertex_to_node(*pv, to_vertex);
                    if (unstable[to_node])
                        continue;

                    prog(tmp.data(), pms.data() + k * to_node, d, pl);
                    if (best_to == -1 || pm_less(tmp.data(), best.data(), d, pl)) {
                        for (int i = 0; i < k; i++) {
                            best[i] = tmp[i];
                        }
                        best_to = to_node;
                    }
                }

                // m stays stable only if a stable successor still justifies its measure
                if (best_to != -1 && !pm_less(pms.data() + k * m, best.data(), d, pl)) {
                    continue;
                }
            }

            unstable[m] = 1;
            q.push(m);
        }
    }

    // Every vertex that stayed stable is won by player 1-pl: set its measure to top.
    // Only the counts depend on parity (counts[d] tracks measures of parity d & 1).
    for (int i = 0; i < boost::num_vertices(*pv); i++) {
        if (unstable[i] == 0 && pms[k * i + 1 - pl] != -1) {
            auto vertex = node_to_vertex(*pv, i);
            if (((*pv)[vertex].priority & 1) != pl) {
                counts[(*pv)[vertex].priority]--;
            }
            pms[k * i + 1 - pl] = -1;
            todo_push(i);
        }
    }
}

/**
 * Resolve vertices with cycle measures for player pl once lifting has stopped
 * (after Oink's SPMSolver, van Dijk, TACAS 2018; Apache 2.0).
 *
 * A cycle measure exceeds its bound at some priority. If it exceeds it at the
 * highest remaining priority of parity pl (top; -1 if there is none), the vertex
 * is won by pl. top is lowered as priorities are used up. Otherwise the
 * opponent's best exit from the cycle vertices is taken (one lift, with its
 * strategy recorded); if there is no exit, the cycle vertices that cannot escape
 * are won by pl.
 */
void ProgressiveSmallProgressMeasuresSolver::analyse_cycles(int pl, int &top) {
    const int n_vertices = boost::num_vertices(*pv);
    std::vector<int> cycles;
    int best_from = -1, best_to = -1;
    for (int i = 0; i < k; i++) {
        best[i] = 0;
    }

    for (int n = 0; n < n_vertices; n++) {
        int *pm = pms.data() + k * n;
        if (pm[pl] == -1) {
            continue; // already won
        }
        const int c = pm_cycles(pm, pl);
        if (c == -1) {
            continue; // not a cycle measure
        }
        const auto vertex = node_to_vertex(*pv, n);
        const int d = (*pv)[vertex].priority;
        if (c == top) {
            pm[pl] = -1;
            todo_push(n);
            if ((d & 1) == pl) {
                counts[d]--;
            }
            continue;
        }

        cycles.push_back(n);
        if ((*pv)[vertex].player != pl) {
            // Candidate exit: a successor not won by pl whose measure increases n's measure least.
            for (const auto &edge : boost::make_iterator_range(boost::out_edges(vertex, *pv))) {
                const int to = vertex_to_node(*pv, boost::target(edge, *pv));
                int *pm_to = pms.data() + k * to;
                if (pm_to[pl] == -1) {
                    continue;
                }
                prog(tmp.data(), pm_to, d, pl);
                if (!pm_less(pm, tmp.data(), d, pl)) {
                    continue;
                }
                // Compare from priority 0: candidates come from cycle vertices of different priorities.
                if (best_to == -1 || pm_less(tmp.data(), best.data(), 0, pl)) {
                    for (int i = pl; i < k; i += 2) {
                        best[i] = tmp[i];
                    }
                    best_from = n;
                    best_to = to;
                }
            }
        }
    }

    if (best_to != -1) {
        strategy[best_from] = best_to;
        pm_copy(pms.data() + k * best_from, best.data(), pl);
        todo_push(best_from);
    } else {
        // No exit: the cycle vertices from which the opponent cannot escape are won by pl.
        std::vector<char> cm(n_vertices, 0);
        std::queue<int> escaped;
        for (int n : cycles) {
            cm[n] = 1;
        }
        const auto can_escape = [&](int n) {
            const auto vertex = node_to_vertex(*pv, n);
            const bool owned = (*pv)[vertex].player == pl;
            for (const auto &edge : boost::make_iterator_range(boost::out_edges(vertex, *pv))) {
                const int m = vertex_to_node(*pv, boost::target(edge, *pv));
                if (owned && cm[m]) {
                    return false; // pl can stay in the cycle set
                }
                if (!owned && pms[k * m + pl] != -1 && !cm[m]) {
                    return true; // the opponent can leave to a vertex not won by pl
                }
            }
            return owned;
        };
        for (int n : cycles) {
            if (can_escape(n)) {
                cm[n] = 0;
                escaped.push(n);
            }
        }
        while (!escaped.empty()) {
            const int n = escaped.front();
            escaped.pop();
            for (const auto &edge : boost::make_iterator_range(boost::in_edges(node_to_vertex(*pv, n), *pv))) {
                const int m = vertex_to_node(*pv, boost::source(edge, *pv));
                if (cm[m] && can_escape(m)) {
                    cm[m] = 0;
                    escaped.push(m);
                }
            }
        }
        for (int n : cycles) {
            if (cm[n]) {
                pms[k * n + pl] = -1;
                todo_push(n);
                const int d = (*pv)[node_to_vertex(*pv, n)].priority;
                if ((d & 1) == pl) {
                    counts[d]--;
                }
            }
        }
    }

    if (top >= 0 && counts[top] == 0) {
        while (top > 0 && counts[top] == 0) {
            top -= 2;
        }
    }
}

void ProgressiveSmallProgressMeasuresSolver::todo_push(int node) {
    if (dirty[node] == 0) {
        dirty[node] = 1;
        todo.push(node);
    }
}

int ProgressiveSmallProgressMeasuresSolver::todo_pop() {
    int node = todo.front();
    todo.pop();
    dirty[node] = 0;
    return node;
}

int ProgressiveSmallProgressMeasuresSolver::vertex_to_node(const graph::Graph &game, graph::Vertex vertex) {
    return static_cast<int>(boost::get(boost::vertex_index, game, vertex));
}

graph::Vertex ProgressiveSmallProgressMeasuresSolver::node_to_vertex(const graph::Graph &game, int node) {
    return boost::vertex(node, game);
}

} // namespace parity
} // namespace ggg
