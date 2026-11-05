#include "libggg/parity/solvers/priority_promotion.hpp"
#include "libggg/graphs/graph_utilities.hpp"
#include "libggg/graphs/player_utilities.hpp"
#include "libggg/graphs/priority_utilities.hpp"
#include <algorithm>
#include <cassert>

namespace ggg {
namespace parity {

PriorityPromotionSolver::Solution PriorityPromotionSolver::solve(const Graph &graph) {
    assert(graphs::priority_utilities::get_max_priority(graph) <= static_cast<int>(boost::num_vertices(graph)) &&
           "priorities must be compressed (see compress_priorities)");

    // Initialize solution
    Solution solution;

    // Check for empty graph
    const auto [VERTICES_BEGIN, VERTICES_END] = boost::vertices(graph);
    if (VERTICES_BEGIN == VERTICES_END) {

        return solution;
    }

    // Initialize algorithm state
    graph_ = &graph;
    initialize(graph);

    // Get vertices sorted by priority (highest to lowest) using new priority utilities
    sorted_vertices_ = graphs::priority_utilities::get_vertices_by_priority_descending(graph);

    // Initialize tracking data structures using maps for safety
    region_.clear();
    strategy_.clear();
    disabled_.clear();
    regions_.resize(max_priority_ + 1);
    inverse_.resize(max_priority_ + 1);

    // Initialize vertex states following Oink's approach
    for (Vertex v : sorted_vertices_) {
        region_[v] = disabled_[v] ? -2 : get_original_priority(v);
        has_strategy_[v] = false;
        disabled_[v] = false; // Initially no vertex is disabled
    }

    // Start main algorithm loop from first vertex (highest priority)
    int i = 0;

    /**
     * Two loops: the outer (normal) loop, and the inner (promotion-chain) loop.
     * The outer loop does region setup and attractor on the full region.
     * The inner loop only attracts from the promoted region.
     */

    while (i < static_cast<int>(sorted_vertices_.size())) {
        // Get current priority and skip all disabled/attracted vertices
        int p = get_original_priority(sorted_vertices_[i]);

        // Skip disabled or already attracted vertices with this priority
        while (i < static_cast<int>(sorted_vertices_.size()) &&
               get_original_priority(sorted_vertices_[i]) == p &&
               (is_disabled(sorted_vertices_[i]) || get_region(sorted_vertices_[i]) > p)) {
            i++;
        }
        if (i >= static_cast<int>(sorted_vertices_.size()))
            break;

        // If empty, possibly reset and continue with next
        if (get_original_priority(sorted_vertices_[i]) != p) {
            if (!regions_[p].empty()) {
                reset_region(p);
            }
            continue;
        }

        // Set representative vertex for this priority
        inverse_[p] = i; // Store the index, not the vertex ID
        queries++;

        // PP: always reset region (following Oink's approach)
        if (setup_region(i, p, true)) {
            // Region not empty, maybe promote
            while (true) {
                int status = get_region_status(i, p);
                if (status == -2) {
                    // Not closed, skip to next priority and break inner loop
                    while (i < static_cast<int>(sorted_vertices_.size()) &&
                           get_original_priority(sorted_vertices_[i]) == p) {
                        i++;
                    }
                    break;
                } else if (status == -1) {
                    // Found dominion
                    set_dominion(p, solution);
                    // Restart algorithm and break inner loop
                    iterations += queries;
                    totpromos += promos;
                    if (queries > maxqueries) {
                        maxqueries = queries;
                    }
                    if (promos > maxpromos) {
                        maxpromos = promos;
                    }
                    queries = 0;
                    promos = 0;
                    i = 0;
                    break;
                } else {
                    // Found promotion, promote
                    promote(p, status);
                    // Continue inner loop with the higher priority
                    i = inverse_[status];
                    p = status;
                }
            }
        } else {
            // Skip to next priority
            while (i < static_cast<int>(sorted_vertices_.size()) &&
                   get_original_priority(sorted_vertices_[i]) == p) {
                i++;
            }
        }
    }

    iterations += queries; // after the last dominion
    totpromos += promos;
    solution.set_statistic("queries", iterations);
    solution.set_statistic("promotions", totpromos);
    solution.set_statistic("dominions", doms);
    solution.set_statistic("max_queries_per_dominion", maxqueries);
    solution.set_statistic("max_promotions_per_dominion", maxpromos);

    return solution;
}

void PriorityPromotionSolver::initialize(const Graph &graph) {
    // Reset counters
    promos = 0;
    doms = 0;
    queries = 0;
    maxpromos = 0;
    maxqueries = 0;
    totpromos = 0;
    iterations = 0;
    // Initialize vertex data using maps
    vertex_priority_.clear();
    vertex_player_.clear();
    max_priority_ = 0;
    // Initialize vertex data
    const auto [VERTICES_BEGIN, VERTICES_END] = boost::vertices(graph);
    for (auto it = VERTICES_BEGIN; it != VERTICES_END; ++it) {
        Vertex v = *it;
        int priority = graph[v].priority;
        int player = graph[v].player;
        vertex_priority_[v] = priority;
        vertex_player_[v] = player;
        max_priority_ = std::max(max_priority_, priority);
    }
}

void PriorityPromotionSolver::attract(int priority, const std::vector<Vertex> &seeds) {
    const int player = priority & 1;
    const auto in_subgame = [&](Vertex v) { return !is_disabled(v) && get_region(v) <= priority; };
    // After promote(), the region also holds vertices processed before this call. The escape
    // counters must leave those out, so track the region vertices processed in this call.
    const bool has_processed = seeds.size() < regions_[priority].size();
    std::set<Vertex> fresh;
    if (has_processed) {
        fresh.insert(seeds.begin(), seeds.end());
    }

    // The subgame is the region and the lower regions; the region is the attractor.
    graphs::player_utilities::extend_attractor(
        *graph_, player, seeds, in_subgame, [&](Vertex v) { return get_region(v) == priority; },
        [&](Vertex v) {
            return in_subgame(v) && (!has_processed || get_region(v) < priority || fresh.count(v) > 0);
        },
        [&](Vertex v, Vertex successor) {
            const bool is_player = get_player(v) == player;
            if (get_region(v) == priority) {
                // Already in the region: give it a strategy if it has none yet
                if (is_player && !has_strategy(v)) {
                    strategy_[v] = successor;
                    has_strategy_[v] = true;
                }
                return false;
            }
            regions_[priority].push_back(v);
            region_[v] = priority;
            if (has_processed) {
                fresh.insert(v);
            }
            has_strategy_[v] = is_player; // No strategy for opponent
            if (is_player) {
                strategy_[v] = successor;
            }
            return true;
        });
}

void PriorityPromotionSolver::promote(int from_priority, int to_priority) {
    assert(from_priority < to_priority);
    promos++;

    // Move all vertices from source region to target region
    auto &from_region = regions_[from_priority];
    auto &to_region = regions_[to_priority];

    for (Vertex v : from_region) {
        region_[v] = to_priority;
    }

    // Merge regions
    to_region.insert(to_region.end(), from_region.begin(), from_region.end());

    // Attract from newly promoted vertices
    attract(to_priority, from_region);
    from_region.clear();
}

void PriorityPromotionSolver::reset_region(int priority) {
    auto &region_vertices = regions_[priority];

    for (Vertex v : region_vertices) {
        if (is_disabled(v)) {
            region_[v] = -2; // Mark as disabled region
        } else if (get_region(v) == priority) {
            region_[v] = get_original_priority(v); // Reset to original priority
            has_strategy_[v] = false;              // Reset strategy
        }
    }

    region_vertices.clear();
}

bool PriorityPromotionSolver::setup_region(int vertex_index, int priority, bool must_reset) {
    // PP always resets (must_reset is always true in PP)
    if (!regions_[priority].empty()) {
        reset_region(priority);
    }

    // Add all escapes (vertices with original priority p that should be in the region)
    for (int j = vertex_index; j < static_cast<int>(sorted_vertices_.size()) &&
                               get_original_priority(sorted_vertices_[j]) == priority;
         j++) {
        Vertex v = sorted_vertices_[j];

        if (is_disabled(v)) {
            region_[v] = -2; // set to disabled
        } else if (get_region(v) == get_original_priority(v)) {
            // Vertex is at its original priority level, should be in region
            regions_[priority].push_back(v);
            region_[v] = priority;
            has_strategy_[v] = false; // Reset strategy
        }
    }

    // If region is empty, return false
    if (regions_[priority].empty()) {
        return false;
    }

    // Attract to maximize the region
    attract(priority, regions_[priority]);
    return true;
}

void PriorityPromotionSolver::set_dominion(int priority, Solution &solution) {
    const int player = priority & 1;
    auto &region_vertices = regions_[priority];

    std::set<Vertex> dominion_core;
    std::set<Vertex> full_attractor;
    std::map<Vertex, Vertex> strategy_map;
    doms++; // Increment dominions counter

    // Step 1: Collect initial vertices in the dominion (current region)
    for (Vertex v : region_vertices) {
        if (get_region(v) == priority && !is_disabled(v)) {
            dominion_core.insert(v);
            full_attractor.insert(v);
        }
    }

    // Step 2: Compute the attractor in the subgame of the vertices not yet solved
    const auto not_disabled = [&](Vertex v) { return !is_disabled(v); };
    const auto add = [&](Vertex v, Vertex successor) {
        if (!full_attractor.insert(v).second) {
            return false;
        }
        if (get_player(v) == player) {
            strategy_map[v] = successor;
        }
        return true;
    };
    graphs::player_utilities::extend_attractor(
        *graph_, player, dominion_core, not_disabled, [&](Vertex v) { return full_attractor.count(v) > 0; },
        not_disabled, add);

    // Step 3: Mark all vertices in the full attractor as won by the player
    for (Vertex v : full_attractor) {
        solution.set_winning_player(v, player);
        disabled_[v] = true;
    }

    // Step 4: Set strategies of the winning player: inside the dominion from the
    // region, outside it from the attractor computation. Read the region's strategies
    // now: entries of other vertices may be left over from earlier, reset regions.
    for (Vertex v : dominion_core) {
        if (get_player(v) == player && has_strategy(v)) {
            solution.set_strategy(v, get_strategy(v));
        }
    }
    for (const auto &[from, to] : strategy_map) {
        int vertex_owner = get_player(from);
        // PLAYER is the winning player for this dominion
        if (vertex_owner == player) {
            solution.set_strategy(from, to);
        }
        // If vertex_owner != PLAYER, then this vertex is owned by the opponent
        // and should not have a strategy set
    }
}

int PriorityPromotionSolver::get_region_status(int vertex_index, int priority) {
    const int player = priority & 1;

    // Check if the region is closed in the subgame
    for (int j = vertex_index; j < static_cast<int>(sorted_vertices_.size()) &&
                               get_original_priority(sorted_vertices_[j]) == priority;
         j++) {
        Vertex v = sorted_vertices_[j];

        if (is_disabled(v) || get_region(v) > priority) {
            continue; // Skip disabled or higher regions
        }

        if (get_player(v) == player) {
            // Region player owns this vertex - must have a strategy
            if (!has_strategy(v)) {
                return -2; // Region is open
            }
        } else {
            // Opponent owns this vertex - check for escapes to lower regions
            for (auto out_edge : boost::make_iterator_range(boost::out_edges(v, *graph_))) {
                Vertex succ = boost::target(out_edge, *graph_);
                if (is_disabled(succ))
                    continue;
                if (get_region(succ) < priority) {
                    return -2; // Open - escape to lower region
                }
            }
        }
    }

    // Region is closed, find promotion target (lowest higher region)
    int lowest_promotion_target = -1;

    // Check for promotion opportunities (exits to higher regions)
    for (Vertex v : regions_[priority]) {
        if (get_player(v) != player) {
            // Check successors for higher regions
            for (auto out_edge : boost::make_iterator_range(boost::out_edges(v, *graph_))) {
                Vertex succ = boost::target(out_edge, *graph_);
                if (is_disabled(succ))
                    continue;
                int succ_region = get_region(succ);
                if (succ_region > priority &&
                    (succ_region < lowest_promotion_target || lowest_promotion_target == -1)) {
                    lowest_promotion_target = succ_region;
                }
            }
        }
    }

    return lowest_promotion_target; // -1 if dominion, target region otherwise
}
} // namespace parity
} // namespace ggg
