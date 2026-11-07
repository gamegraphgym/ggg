#pragma once

#include "libggg/arena/arena.hpp"
#include "libggg/parity/graph.hpp"
#include "libggg/solutions/statistics.hpp"
#include "libggg/solvers/solver.hpp"
#include <string>
#include <vector>

namespace ggg {
namespace parity {

/**
 * @brief Priority Promotion (PP) parity game solver
 *
 * Implementation of the Priority Promotion algorithm for solving parity games
 * based on @cite DBLP:journals/fmsd/BenerecettiDM18. The implementation follows
 * the approach from the Oink solver @cite DBLP:conf/tacas/Dijk18.
 *
 * The algorithm iterates vertices from highest to lowest priority, maintaining
 * regions of vertices and promoting them to higher priorities when regions become
 * closed. When a region becomes a dominion, all vertices in it are solved.
 *
 * Statistics: `queries` (regions set up), `promotions`, `dominions`, and the most queries and promotions spent
 * finding one dominion (`max_queries_per_dominion`, `max_promotions_per_dominion`).
 *
 * The game is copied once into an arena::ExplicitArena and flat per-vertex arrays; the algorithm never walks the
 * graph. The arena lists successors and predecessors in the order of Boost's out- and in-edges, which the graph
 * types keep sorted (setS edge lists), so ties are broken as on the graph.
 *
 * Time complexity: O(2^n), Space: O(n + m)
 */

class PriorityPromotionSolver
    : public ggg::solvers::Solver<graph::Graph, ggg::solutions::WithStatistics<ggg::solutions::RSSolution<graph::Graph>>> {
  public:
    using Vertex = graph::Vertex;
    using Graph = graph::Graph;
    using Solution = ggg::solutions::WithStatistics<ggg::solutions::RSSolution<graph::Graph>>;

    /**
     * @brief Solve the parity game using priority promotion algorithm
     * @param graph Parity graph to solve; its priorities must be compressed
     *        (largest priority <= number of vertices, see priority_utilities::compress_priorities)
     * @return Solution with winning regions and strategies
     */
    Solution solve(const Graph &graph) override;

    /**
     * @brief Get solver name
     * @return Solver description
     */
    std::string get_name() const override {
        return "Priority Promotion (PP) Parity Game Solver";
    }

  private:
    // Algorithm state, indexed by vertex id (the game is copied once into game_ and flat arrays)
    int max_priority_;
    const arena::ExplicitArena *game_;           // set at the start of solve(), valid for its duration
    std::vector<int> priority_;                  // vertex -> original priority
    std::vector<int> region_;                    // vertex -> current region (priority)
    std::vector<arena::Vertex> strategy_;        // vertex -> successor in its region, or NO_VERTEX
    std::vector<char> disabled_;                 // vertex -> solved
    std::vector<arena::Vertex> sorted_vertices_; // by priority, highest first

    // Priority/region data structures
    std::vector<std::vector<arena::Vertex>> regions_; // priority -> list of vertices in region
    std::vector<int> inverse_;                        // priority -> representative index in sorted_vertices_

    /**
     * @brief Copy the game into game_ and the per-vertex arrays, and reset the counters
     * @param graph Input parity graph
     * @param game Its arena (arena::make_arena(graph))
     */
    void initialize(const Graph &graph, const arena::ExplicitArena &game);

    // Scratch space of extend_attractor(), restored after each call
    std::vector<int> escapes_;            // opponent vertex -> successors not yet processed, -1 if not met
    std::vector<arena::Vertex> met_;      // the vertices whose escapes_ entry is set
    std::vector<arena::Vertex> worklist_; // FIFO, read from the front
    std::vector<char> fresh_;             // vertex -> processed in the current attract() call
    std::vector<char> dominion_;          // vertex -> in the dominion's attractor (set_dominion(); then solved)

    /**
     * @brief Extend an attractor in place by backward search with escape counters, on game_
     *
     * graphs::player_utilities::extend_attractor on the arena, with the same visiting order:
     * the in-edges of each worklist vertex in order of source, the worklist first in first out.
     * O(k + E') time for k seeds and attracted vertices and E' the edges incident to them.
     */
    template <typename InSubgame, typename InAttractor, typename Unprocessed, typename Attract>
    void extend_attractor(int player, const std::vector<arena::Vertex> &seeds, InSubgame in_subgame,
                          InAttractor in_attractor, Unprocessed unprocessed, Attract attract);

    /**
     * @brief Attract vertices to a given priority region
     *
     * O(k + E'), where k counts @p seeds and attracted vertices and E'
     * the edges incident to them (see extend_attractor()).
     * @param priority Target priority to attract to
     * @param seeds Region vertices whose predecessors have not been attracted yet
     */
    void attract(int priority, const std::vector<arena::Vertex> &seeds);

    /**
     * @brief Promote all vertices from one priority to another
     * @param from_priority Source priority
     * @param to_priority Target priority
     */
    void promote(int from_priority, int to_priority);

    /**
     * @brief Reset a region by moving vertices back to their original priorities
     * @param priority Priority region to reset
     */
    void reset_region(int priority);

    /**
     * @brief Setup a region for processing
     * @param vertex_index Current vertex index in sorted_vertices_
     * @param priority Priority to setup
     * @param must_reset Whether the region must be reset
     * @return True if region is non-empty and ready
     */
    bool setup_region(int vertex_index, int priority, bool must_reset);

    /**
     * @brief Mark a region as a dominion and solve all vertices in it
     * @param priority Priority of the dominion
     * @param solution Solution object to update
     */
    void set_dominion(int priority, Solution &solution);

    /**
     * @brief Check the status of a region (closed, open, or can be promoted)
     * @param vertex_index Current vertex index in sorted_vertices_
     * @param priority Priority to check
     * @return -1 for dominion, -2 for open, or target priority for promotion
     */
    int get_region_status(int vertex_index, int priority);

    /// Original priority of a vertex.
    int get_original_priority(arena::Vertex v) const { return priority_[v]; }

    /// Player (0 or 1) of a vertex.
    int get_player(arena::Vertex v) const { return game_->owner(v); }

    /// Whether a vertex is disabled (already solved).
    bool is_disabled(arena::Vertex v) const { return disabled_[v] != 0; }

    /// Current region/priority of a vertex (-2 if disabled).
    int get_region(arena::Vertex v) const { return region_[v]; }

    /// Whether a vertex has a strategy set.
    bool has_strategy(arena::Vertex v) const { return strategy_[v] != arena::NO_VERTEX; }

    /// Strategy of a vertex (only call if has_strategy() returns true).
    arena::Vertex get_strategy(arena::Vertex v) const { return strategy_[v]; }

    // Statistic fields
    uint iterations; // Total number of queries needed for the game solution
    uint totpromos;  // Total number of promotions needed for the game solution
    uint maxqueries; // Maximal number of queries needed for finding a dominion
    uint maxpromos;  // Maximal number of promotions needed for finding a dominion
    uint queries;    // Queries since the last dominion
    uint promos;     // Promotions since the last dominion
    uint doms;       // Number of dominions found
};

} // namespace parity
} // namespace ggg