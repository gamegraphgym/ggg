#include "libggg/stochastic_discounted/solvers/value.hpp"
#include "libggg/stochastic_discounted/solvers/solution.hpp"
#include "libggg/utils/logging.hpp"
#include <cmath>

namespace ggg {
namespace stochastic_discounted {

namespace g = ggg::stochastic_discounted::graph;
using graphs_t = g::Graph;

auto StochasticDiscountedValueSolver::solve(const graphs_t &graph) -> ValueSolutionType {
    LGG_INFO("Starting Value Iteration solver for stochastic discounted game");

    ValueSolutionType solution;
    if (boost::num_vertices(graph) == 0) {
        LGG_WARN("Empty graph provided");
        return solution;
    }

    lifts = 0;
    iterations = 0;
    const FlatGame game(graph); // copies the graph once

    int num_vertices = boost::num_vertices(graph);
    // A probabilistic vertex starts at 0: as a std::map's default, it lifts once (see the test below).
    strategy.assign(num_vertices, 0);
    sol.assign(num_vertices, 0.0);
    TAtr.resize(num_vertices);
    BAtr.resize(num_vertices);

    // Initialize all vertices
    for (int vertex = 0; vertex < num_vertices; ++vertex) {
        BAtr[vertex] = false;
    }

    // Add non-probabilistic vertices to the work queue
    for (const auto vertex : game.player_vertices) {
        strategy[vertex] = -1;
        TAtr.push(vertex);
        BAtr[vertex] = true;
    }

    int pos;
    int best_succ;
    double sum;
    double best;
    double max_change;
    // A pass that changes no value by more than threshold has Bellman residual at most threshold,
    // so the values are within threshold / (1 - max_discount) = epsilon of the optimal values.
    const double epsilon = 1e-7;
    const double max_discount = graphs::discount_utilities::get_max_discount(graph);
    const double threshold = epsilon * (1.0 - max_discount);

    // Outer loop: continue until convergence
    do {
        max_change = 0.0;

        while (TAtr.nonempty()) {
            iterations++;
            pos = TAtr.pop();
            BAtr[pos] = false;
            oldcost = sol[pos];
            best_succ = -1;
            const auto successors = game.arena.successors(pos);
            for (std::size_t k = 0; k < successors.size(); ++k) {
                const auto successor = static_cast<int>(successors[k]);
                const std::size_t e = game.arena.first_out_edge(pos) + k;
                const auto &reach = game.reach_through(pos, successor);
                if (best_succ == -1) {
                    best_succ = successor;
                    best = 0;
                    for (const auto &[TARGET, PROB] : reach) {
                        best += (PROB * game.discount[e] *
                                 sol[TARGET]);
                    }
                    best += game.weight[e];
                } else {
                    sum = 0;
                    for (const auto &[TARGET, PROB] : reach) {
                        sum += (PROB * game.discount[e] *
                                sol[TARGET]);
                    }
                    sum += game.weight[e];
                    if ((game.arena.owner(pos) == 0 && sum > best) ||
                        (game.arena.owner(pos) == 1 && sum < best)) {
                        best_succ = successor;
                        best = sum;
                    }
                }
            }
            if (std::abs(sol[pos] - best) > threshold || strategy[pos] == -1) {
                lifts++;
                double change = std::abs(sol[pos] - best);
                max_change = std::max(max_change, change);
                sol[pos] = best;

                for (const auto pred : game.arena.predecessors(pos)) {
                    if (!BAtr[pred]) {
                        TAtr.push(pred);
                        BAtr[pred] = true;
                    }
                }
            }
            // On every visit, not only when the value moves: a successor's value can change the best move
            // of a vertex whose own value stays as it is.
            strategy[pos] = best_succ;
        }

        // Re-add all non-probabilistic vertices if not converged
        if (max_change > 0.0) {
            for (const auto vertex : game.player_vertices) {
                if (!BAtr[vertex]) {
                    TAtr.push(vertex);
                    BAtr[vertex] = true;
                }
            }
        }
    } while (max_change > 0.0);

    set_solution(game, sol, strategy, solution, epsilon);

    solution.set_statistic("iterations", iterations);
    solution.set_statistic("lifts", lifts);
    return solution;
}

} // namespace stochastic_discounted
} // namespace ggg
