#include "libggg/buechi/solvers/attractor.hpp"
#include "libggg/graphs/player_utilities.hpp"
#include "libggg/utils/logging.hpp"
#include <boost/graph/adjacency_list.hpp>
#include <boost/range/iterator_range.hpp>
#include <cstddef>
#include <set>

namespace ggg {
namespace buechi {

namespace {

using Graph = ggg::parity::graph::Graph;
using Vertex = ggg::parity::graph::Vertex;

/// Give each vertex of @p region owned by @p player a move to a successor inside @p region.
void move_within(const Graph &graph, const std::set<Vertex> &region, int player, AttractorSolver::Solution &solution) {
    for (const auto vertex : region) {
        if (graph[vertex].player != player || solution.has_strategy(vertex)) {
            continue;
        }
        for (const auto &edge : boost::make_iterator_range(boost::out_edges(vertex, graph))) {
            if (region.count(boost::target(edge, graph))) {
                solution.set_strategy(vertex, boost::target(edge, graph));
                break;
            }
        }
    }
}

} // namespace

AttractorSolver::Solution AttractorSolver::solve(const ggg::parity::graph::Graph &graph) {
    using graphs::player_utilities::compute_attractor;
    constexpr int buechi_player = 1; // wins if a vertex of priority 1 is visited infinitely often
    constexpr int opponent = 1 - buechi_player;

    Solution solution;
    const auto [vertices_begin, vertices_end] = boost::vertices(graph);
    std::set<Vertex> active(vertices_begin, vertices_end);
    std::size_t rounds = 0;
    std::size_t attractors = 0;

    while (!active.empty()) {
        ++rounds;
        std::set<Vertex> accepting;
        for (const auto vertex : active) {
            if (graph[vertex].priority == 1) {
                accepting.insert(vertex);
            }
        }
        const auto [reach, reach_strategy] = compute_attractor(graph, accepting, buechi_player, &active);
        ++attractors;

        // From vertices outside reach, the opponent can avoid accepting vertices for good.
        std::set<Vertex> avoid;
        for (const auto vertex : active) {
            if (!reach.count(vertex)) {
                avoid.insert(vertex);
            }
        }

        if (avoid.empty()) {
            // The Büchi player can reach accepting vertices again and again from everywhere in active.
            for (const auto vertex : active) {
                solution.set_winning_player(vertex, buechi_player);
            }
            for (const auto &[from, to] : reach_strategy) {
                if (graph[from].player == buechi_player) {
                    solution.set_strategy(from, to);
                }
            }
            move_within(graph, active, buechi_player, solution); // accepting vertices: any move within active
            break;
        }

        // avoid is a trap for the Büchi player; the opponent wins its attractor.
        const auto [lost, lost_strategy] = compute_attractor(graph, avoid, opponent, &active);
        ++attractors;
        for (const auto vertex : lost) {
            solution.set_winning_player(vertex, opponent);
            active.erase(vertex);
        }
        for (const auto &[from, to] : lost_strategy) {
            if (graph[from].player == opponent) {
                solution.set_strategy(from, to);
            }
        }
        move_within(graph, avoid, opponent, solution);
    }

    solution.set_statistic("rounds", rounds);
    solution.set_statistic("attractors", attractors);
    LGG_DEBUG("Buechi game solved");
    return solution;
}

} // namespace buechi
} // namespace ggg
