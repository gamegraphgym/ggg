#pragma once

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
    const graph::Graph *pv;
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

    void init(const graph::Graph &game);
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
    int vertex_to_node(const graph::Graph &game, graph::Vertex vertex);
    graph::Vertex node_to_vertex(const graph::Graph &game, int node);
};

} // namespace parity
} // namespace ggg
