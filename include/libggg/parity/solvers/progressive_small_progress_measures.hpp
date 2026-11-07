#pragma once

#include "libggg/arena/arena.hpp"
#include "libggg/parity/graph.hpp"
#include "libggg/solutions/statistics.hpp"
#include "libggg/solvers/solver.hpp"
#include <queue>
#include <string>
#include <vector>

namespace ggg {
namespace parity {

/**
 * @brief Progressive Small Progress Measures parity game solver
 *
 * Implementation of the Progressive Small Progress Measures algorithm
 * based on @cite DBLP:conf/stacs/Jurdzinski00. This algorithm uses
 * progress measures to efficiently solve parity games.
 *
 * Statistics: `lifts` (successful lifts) and `rounds` (of lifting followed by cycle analysis).
 *
 * The game is copied once into an arena::ExplicitArena and a priority array; the algorithm never walks the graph.
 * The arena lists successors and predecessors in the order of Boost's out- and in-edges, which the graph types keep
 * sorted (setS edge lists), so ties are broken as on the graph.
 */
class ProgressiveSmallProgressMeasuresSolver
    : public ggg::solvers::Solver<graph::Graph, ggg::solutions::WithStatistics<ggg::solutions::RSSolution<graph::Graph>>> {
  public:
    using Solution = ggg::solutions::WithStatistics<ggg::solutions::RSSolution<graph::Graph>>;
    ProgressiveSmallProgressMeasuresSolver() = default;
    /**
     * @brief Solve the parity game
     * @param graph Parity graph to solve; its priorities must be compressed
     *        (largest priority <= number of vertices, see priority_utilities::compress_priorities)
     */
    Solution solve(const graph::Graph &graph) override;
    std::string get_name() const override { return "Progressive Small Progress Measures"; }

  private:
    const arena::ExplicitArena *pv; // set at the start of solve(), valid for its duration
    std::vector<int> priority;      // vertex -> priority
    int n_vertices;
    int k;
    std::vector<int> pms;
    std::vector<int> strategy;
    std::vector<int> counts;
    std::vector<int> tmp;
    std::vector<int> best;
    std::vector<int> dirty;
    std::vector<int> unstable;
    std::queue<int> todo;
    int64_t lift_count;

    void init(const graph::Graph &graph, const arena::ExplicitArena &game);
    bool pm_less(int *a, int *b, int d, int pl);
    void pm_copy(int *dst, int *src, int pl);
    void prog(int *dst, int *src, int d, int pl);
    int pm_cycles(int *a, int pl);
    void analyse_cycles(int pl, int &top);
    bool canlift(int node, int pl);
    bool lift(int node, int target);
    void update(int pl);
    void todo_push(int node);
    int todo_pop();
};

} // namespace parity
} // namespace ggg
