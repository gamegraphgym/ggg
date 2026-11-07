#include "libggg/parity/solvers/progressive_small_progress_measures.hpp"
#include "libggg/graphs/priority_utilities.hpp"
#include <cassert>
#include <queue>
#include <vector>

namespace ggg {
namespace parity {

ProgressiveSmallProgressMeasuresSolver::Solution ProgressiveSmallProgressMeasuresSolver::solve(const graph::Graph &graph) {
    assert(graphs::priority_utilities::get_max_priority(graph) <= static_cast<int>(boost::num_vertices(graph)) &&
           "priorities must be compressed (see compress_priorities)");
    // Copy the graph once: vertex ids are its vertex descriptors.
    const arena::ExplicitArena game = arena::make_arena(graph);
    init(graph, game);

    for (int i = 0; i < k * n_vertices; i++) {
        pms[i] = 0;
    }

    for (int i = 0; i < n_vertices; i++) {
        strategy[i] = -1;
    }

    for (int i = 0; i < k; i++) {
        counts[i] = 0;
    }

    for (int node = 0; node < n_vertices; node++) {
        counts[priority[node]]++;
    }

    for (int n = 0; n < n_vertices; n++) {
        dirty[n] = 0;
    }

    lift_count = 0;

    for (int n = n_vertices - 1; n >= 0; n--) {
        if (lift(n, -1)) {
            for (const int from_node : pv->predecessors(n)) {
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

            for (const int from_node : pv->predecessors(n)) {
                if (lift(from_node, n)) {
                    todo_push(from_node);
                }
            }

            if (last_update + 10 * n_vertices < lift_count) {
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

    for (int node = 0; node < n_vertices; node++) {
        int *pm = pms.data() + k * node;

        assert((pm[0] == -1) != (pm[1] == -1)); // exactly one player wins each vertex

        int winner = pm[0] == -1 ? 0 : 1;
        solution.set_winning_player(node, winner);

        if (pv->owner(node) == winner && strategy[node] != -1) {
            solution.set_strategy(node, strategy[node]);
        }
    }

    return solution;
}

void ProgressiveSmallProgressMeasuresSolver::init(const graph::Graph &graph, const arena::ExplicitArena &game) {
    pv = &game;
    priority = arena::vertex_labels(graph, [](const auto &props) { return props.priority; });
    n_vertices = static_cast<int>(game.num_vertices());
    k = graphs::priority_utilities::get_max_priority(graph) + 1;
    if (k < 2)
        k = 2;

    int vertex_count = n_vertices;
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

    const int d = priority[node];

    if (pv->owner(node) == pl) {
        for (const int to_node : pv->successors(node)) {
            prog(tmp.data(), pms.data() + k * to_node, d, pl);
            if (pm_less(pm, tmp.data(), d, pl))
                return true;
        }
        return false;
    } else {
        int best_to = -1;
        for (const int to_node : pv->successors(node)) {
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

    const int pl_max = pv->owner(node);
    const int pl_min = 1 - pl_max;
    const int d = priority[node];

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
            for (const int to_node : pv->successors(node)) {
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
        for (const int to_node : pv->successors(node)) {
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

    for (int i = 0; i < n_vertices; i++) {
        unstable[i] = 0;
        if (pms[k * i + pl] == -1 || canlift(i, pl) || pm_cycles(pms.data() + k * i, pl) != -1) {
            unstable[i] = 1;
            q.push(i);
        }
    }

    while (!q.empty()) {
        int n = q.front();
        q.pop();

        for (const int m : pv->predecessors(n)) {
            if (unstable[m])
                continue;

            if (pv->owner(m) != pl) {
                int best_to = -1;
                const int d = priority[m];

                for (const int to_node : pv->successors(m)) {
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
    for (int i = 0; i < n_vertices; i++) {
        if (unstable[i] == 0 && pms[k * i + 1 - pl] != -1) {
            if ((priority[i] & 1) != pl) {
                counts[priority[i]]--;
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
        const int d = priority[n];
        if (c == top) {
            pm[pl] = -1;
            todo_push(n);
            if ((d & 1) == pl) {
                counts[d]--;
            }
            continue;
        }

        cycles.push_back(n);
        if (pv->owner(n) != pl) {
            // Candidate exit: a successor not won by pl whose measure increases n's measure least.
            for (const int to : pv->successors(n)) {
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
            const bool owned = pv->owner(n) == pl;
            for (const int m : pv->successors(n)) {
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
            for (const int m : pv->predecessors(n)) {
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
                const int d = priority[n];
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

} // namespace parity
} // namespace ggg
