#include "libggg/stochastic_discounted/solvers/value.hpp"
#include "libggg/stochastic_discounted/solvers/solution.hpp"
#include "libggg/utils/logging.hpp"
#include <boost/graph/graph_utility.hpp>
#include <map>

namespace ggg {
namespace stochastic_discounted {

namespace g = ggg::stochastic_discounted::graph;
using graphs_t = g::Graph;

auto StochasticDiscountedValueSolver::solve(const graphs_t &graph) -> ggg::solutions::RSQSolution<graphs_t> {
    LGG_INFO("Starting Value Iteration solver for stochastic discounted game");

    ggg::solutions::RSQSolution<graphs_t> solution;
    if (boost::num_vertices(graph) == 0) {
        LGG_WARN("Empty graph provided");
        return solution;
    }

    lifts = 0;
    iterations = 0;
    const auto distributions = g::get_probabilistic_distributions(graph);

    int num_vertices = boost::num_vertices(graph);
    strategy.clear();
    sol.clear();
    TAtr.resize(num_vertices);
    BAtr.resize(num_vertices);

    const auto [vertices_begin, vertices_end] = boost::vertices(graph);

    // Initialize all vertices
    for (const auto &vertex :
         boost::make_iterator_range(vertices_begin, vertices_end)) {
        sol[vertex] = 0.0;
        BAtr[vertex] = false;
    }

    // Add non-probabilistic vertices to the work queue
    for (const auto &vertex : g::get_non_probabilistic_vertices(graph)) {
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
            const auto [out_edges_begin, out_edges_end] = boost::out_edges(pos,
                                                                           graph);
            for (const auto &gedge :
                 boost::make_iterator_range(out_edges_begin, out_edges_end)) {
                const auto successor = boost::target(gedge, graph);
                const auto curre = edge(pos, successor, graph);
                const auto &reach = g::get_reachable_through_probabilistic(graph, distributions, pos, successor);
                if (best_succ == -1) {
                    best_succ = successor;
                    best = 0;
                    for (const auto &[TARGET, PROB] : reach) {
                        best += (PROB * graph[curre.first].discount *
                                 sol[TARGET]);
                    }
                    best += graph[curre.first].weight;
                } else {
                    sum = 0;
                    for (const auto &[TARGET, PROB] : reach) {
                        sum += (PROB * graph[curre.first].discount *
                                sol[TARGET]);
                    }
                    sum += graph[curre.first].weight;
                    if ((graph[pos].player == 0 && sum > best) ||
                        (graph[pos].player == 1 && sum < best)) {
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
                strategy[pos] = best_succ;

                for (auto in_edge :
                     boost::make_iterator_range(boost::in_edges(pos, graph))) {
                    auto pred = boost::source(in_edge, graph);
                    if (!BAtr[pred]) {
                        TAtr.push(pred);
                        BAtr[pred] = true;
                    }
                }
            }
        }

        // Re-add all non-probabilistic vertices if not converged
        if (max_change > 0.0) {
            for (const auto &vertex :
                 g::get_non_probabilistic_vertices(graph)) {
                if (!BAtr[vertex]) {
                    TAtr.push(vertex);
                    BAtr[vertex] = true;
                }
            }
        }
    } while (max_change > 0.0);

    set_solution(graph, distributions, sol, strategy, solution);

    LGG_TRACE("Solved with ", iterations, " iterations");
    LGG_TRACE("Solved with ", lifts, " lifts");
    return solution;
}

} // namespace stochastic_discounted
} // namespace ggg
