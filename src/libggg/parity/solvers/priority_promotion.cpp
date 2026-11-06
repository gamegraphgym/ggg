#include "libggg/parity/solvers/priority_promotion.hpp"
#include "libggg/graphs/priority_utilities.hpp"
#include <algorithm>
#include <cassert>
#include <numeric>
#include <utility>

namespace ggg {
namespace parity {

PriorityPromotionSolver::Solution PriorityPromotionSolver::solve(const Graph &graph) {
    assert(graphs::priority_utilities::get_max_priority(graph) <= static_cast<int>(boost::num_vertices(graph)) &&
           "priorities must be compressed (see compress_priorities)");

    // Initialize solution
    Solution solution;

    // Check for empty graph
    if (boost::num_vertices(graph) == 0) {

        return solution;
    }

    // Initialize algorithm state: copy the graph once
    const arena::ExplicitArena game = arena::make_arena(graph);
    initialize(graph, game);

    // Vertices sorted by priority (highest to lowest), as priority_utilities::get_vertices_by_priority_descending
    sorted_vertices_.resize(game.num_vertices());
    std::iota(sorted_vertices_.begin(), sorted_vertices_.end(), arena::Vertex{0});
    std::sort(sorted_vertices_.begin(), sorted_vertices_.end(),
              [this](arena::Vertex a, arena::Vertex b) { return priority_[a] > priority_[b]; });

    regions_.assign(max_priority_ + 1, {});
    inverse_.assign(max_priority_ + 1, 0);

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

void PriorityPromotionSolver::initialize(const Graph &graph, const arena::ExplicitArena &game) {
    // Reset counters
    promos = 0;
    doms = 0;
    queries = 0;
    maxpromos = 0;
    maxqueries = 0;
    totpromos = 0;
    iterations = 0;
    // Initialize vertex data: every vertex starts in the region of its own priority, unsolved
    game_ = &game;
    priority_ = arena::vertex_labels(graph, [](const auto &props) { return props.priority; });
    max_priority_ = std::max(0, *std::max_element(priority_.begin(), priority_.end()));
    const std::size_t n = game.num_vertices();
    region_ = priority_;
    strategy_.assign(n, arena::NO_VERTEX);
    disabled_.assign(n, 0);
    escapes_.assign(n, -1);
    met_.clear();
    worklist_.clear();
    fresh_.assign(n, 0);
    dominion_.assign(n, 0);
}

template <typename InSubgame, typename InAttractor, typename Unprocessed, typename Attract>
void PriorityPromotionSolver::extend_attractor(int player, const std::vector<arena::Vertex> &seeds,
                                               InSubgame in_subgame, InAttractor in_attractor,
                                               Unprocessed unprocessed, Attract attract) {
    // Read all seeds before the first callback: attract() may append to the seeds' vector.
    worklist_.assign(seeds.begin(), seeds.end());
    for (std::size_t head = 0; head < worklist_.size(); ++head) {
        const arena::Vertex current = worklist_[head];
        assert(in_subgame(current) && in_attractor(current));
        for (const arena::Vertex predecessor : game_->predecessors(current)) {
            if (!in_subgame(predecessor)) {
                continue;
            }
            if (game_->owner(predecessor) != player) {
                if (in_attractor(predecessor)) {
                    continue;
                }
                int &escapes = escapes_[predecessor];
                if (escapes == -1) {
                    escapes = 0;
                    met_.push_back(predecessor);
                    for (const arena::Vertex successor : game_->successors(predecessor)) {
                        escapes += unprocessed(successor) ? 1 : 0;
                    }
                }
                assert(escapes > 0);
                if (--escapes > 0) {
                    continue;
                }
            }
            if (attract(predecessor, current)) {
                worklist_.push_back(predecessor);
            }
        }
    }
    for (const arena::Vertex v : met_) {
        escapes_[v] = -1;
    }
    met_.clear();
}

void PriorityPromotionSolver::attract(int priority, const std::vector<arena::Vertex> &seeds) {
    const int player = priority & 1;
    const auto in_subgame = [&](arena::Vertex v) { return !is_disabled(v) && get_region(v) <= priority; };
    // After promote(), the region also holds vertices processed before this call. The escape
    // counters must leave those out, so track the region vertices processed in this call.
    const bool has_processed = seeds.size() < regions_[priority].size();
    if (has_processed) {
        for (const arena::Vertex v : seeds) {
            fresh_[v] = 1;
        }
    }

    // The subgame is the region and the lower regions; the region is the attractor.
    extend_attractor(
        player, seeds, in_subgame, [&](arena::Vertex v) { return get_region(v) == priority; },
        [&](arena::Vertex v) {
            return in_subgame(v) && (!has_processed || get_region(v) < priority || fresh_[v] != 0);
        },
        [&](arena::Vertex v, arena::Vertex successor) {
            const bool is_player = get_player(v) == player;
            if (get_region(v) == priority) {
                // Already in the region: give it a strategy if it has none yet
                if (is_player && !has_strategy(v)) {
                    strategy_[v] = successor;
                }
                return false;
            }
            regions_[priority].push_back(v);
            region_[v] = priority;
            if (has_processed) {
                fresh_[v] = 1;
            }
            strategy_[v] = is_player ? successor : arena::NO_VERTEX; // No strategy for opponent
            return true;
        });

    if (has_processed) {
        // The worklist holds the seeds and the vertices attracted in this call.
        for (const arena::Vertex v : worklist_) {
            fresh_[v] = 0;
        }
    }
}

void PriorityPromotionSolver::promote(int from_priority, int to_priority) {
    assert(from_priority < to_priority);
    promos++;

    // Move all vertices from source region to target region
    auto &from_region = regions_[from_priority];
    auto &to_region = regions_[to_priority];

    for (const arena::Vertex v : from_region) {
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

    for (const arena::Vertex v : region_vertices) {
        if (is_disabled(v)) {
            region_[v] = -2; // Mark as disabled region
        } else if (get_region(v) == priority) {
            region_[v] = get_original_priority(v); // Reset to original priority
            strategy_[v] = arena::NO_VERTEX;       // Reset strategy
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
        const arena::Vertex v = sorted_vertices_[j];

        if (is_disabled(v)) {
            region_[v] = -2; // set to disabled
        } else if (get_region(v) == get_original_priority(v)) {
            // Vertex is at its original priority level, should be in region
            regions_[priority].push_back(v);
            region_[v] = priority;
            strategy_[v] = arena::NO_VERTEX; // Reset strategy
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

    // dominion_ marks the attractor below. It is never cleared: its vertices are solved
    // (disabled) at the end, and later calls only ask about unsolved vertices.
    std::vector<arena::Vertex> dominion_core;
    std::vector<arena::Vertex> attracted;
    std::vector<std::pair<arena::Vertex, arena::Vertex>> strategy_moves;
    doms++; // Increment dominions counter

    // Step 1: Collect initial vertices in the dominion (current region), in increasing order
    for (const arena::Vertex v : region_vertices) {
        if (get_region(v) == priority && !is_disabled(v) && dominion_[v] == 0) {
            dominion_[v] = 1;
            dominion_core.push_back(v);
        }
    }
    std::sort(dominion_core.begin(), dominion_core.end());

    // Step 2: Compute the attractor in the subgame of the vertices not yet solved
    const auto not_disabled = [&](arena::Vertex v) { return !is_disabled(v); };
    const auto add = [&](arena::Vertex v, arena::Vertex successor) {
        if (dominion_[v] != 0) {
            return false;
        }
        dominion_[v] = 1;
        attracted.push_back(v);
        if (get_player(v) == player) {
            strategy_moves.emplace_back(v, successor);
        }
        return true;
    };
    extend_attractor(
        player, dominion_core, not_disabled, [&](arena::Vertex v) { return dominion_[v] != 0; }, not_disabled, add);

    // Step 3: Mark all vertices in the full attractor as won by the player
    for (const auto *part : {&dominion_core, &attracted}) {
        for (const arena::Vertex v : *part) {
            solution.set_winning_player(v, player);
            disabled_[v] = 1;
        }
    }

    // Step 4: Set strategies of the winning player: inside the dominion from the
    // region, outside it from the attractor computation. Read the region's strategies
    // now: entries of other vertices may be left over from earlier, reset regions.
    for (const arena::Vertex v : dominion_core) {
        if (get_player(v) == player && has_strategy(v)) {
            solution.set_strategy(v, get_strategy(v));
        }
    }
    for (const auto &[from, to] : strategy_moves) {
        solution.set_strategy(from, to);
    }
}

int PriorityPromotionSolver::get_region_status(int vertex_index, int priority) {
    const int player = priority & 1;

    // Check if the region is closed in the subgame
    for (int j = vertex_index; j < static_cast<int>(sorted_vertices_.size()) &&
                               get_original_priority(sorted_vertices_[j]) == priority;
         j++) {
        const arena::Vertex v = sorted_vertices_[j];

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
            for (const arena::Vertex succ : game_->successors(v)) {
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
    for (const arena::Vertex v : regions_[priority]) {
        if (get_player(v) != player) {
            // Check successors for higher regions
            for (const arena::Vertex succ : game_->successors(v)) {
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
