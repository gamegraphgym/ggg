#pragma once

#include "libggg/parity/graph.hpp"
#include "libggg/solutions/statistics.hpp"
#include "libggg/solvers/solver.hpp"
#include <boost/graph/graph_traits.hpp>
#include <map>
#include <set>
#include <string>

namespace ggg {
namespace parity {

/// Solution of the recursive solver: winning regions, strategies and statistics.
using RecursiveParitySolution = ggg::solutions::WithStatistics<ggg::solutions::RSSolution<graph::Graph>>;

/**
 * @brief Simple recursive parity game solver
 *
 * Implementation of the classical recursive algorithm for parity games
 * based on @cite DBLP:journals/tcs/Zielonka98. This algorithm recursively
 * computes winning regions by finding attractor sets and removing dominated vertices.
 *
 * Statistics: `recursive_calls` (including the outermost one and those on empty subgames), `max_depth` (0 for the
 * outermost call) and `attractors` (attractor computations).
 */
class RecursiveParitySolver : public ggg::solvers::Solver<graph::Graph, RecursiveParitySolution> {
  public:
    RecursiveParitySolver();
    explicit RecursiveParitySolver(size_t max_depth);
    RecursiveParitySolution solve(const graph::Graph &graph) override;
    std::string get_name() const override { return "Recursive Parity Game Solver"; }

  private:
    size_t max_recursion_depth_;

    size_t max_reached_depth_;
    size_t recursive_calls_;
    size_t attractors_;

    std::set<graph::Vertex> working_set_;
    std::map<graph::Vertex, graph::Vertex> vertex_mapping_;

    RecursiveParitySolution solve_internal(const graph::Graph &graph, size_t depth);
    void reset_solve_state();
    graph::Graph create_subgame(const graph::Graph &graph,
                                const std::set<graph::Vertex> &to_remove);
};

} // namespace parity
} // namespace ggg
