#include "libggg/stochastic_discounted/solvers/strategy.hpp"
#include "libggg/stochastic_discounted/solvers/solution.hpp"
#include "libggg/utils/logging.hpp"
#include "libggg/utils/simplex.hpp"
#include <limits>

namespace ggg {
namespace stochastic_discounted {

namespace g = ggg::stochastic_discounted::graph;
using graphs_t = g::Graph;

void StochasticDiscountedStrategySolver::switch_str(const FlatGame &game) {
    for (const auto vertex : game.player_vertices) {
        if (game.arena.owner(vertex) == 0) {
            const std::size_t olde = strategy[vertex];
            double oldval = game.weight[olde];
            const auto &reach = game.reach_through(vertex, game.target(vertex, olde));
            for (const auto &[TARGET, PROB] : reach) {
                oldval += PROB * game.discount[olde] * sol[TARGET];
            }
            const auto successors = game.arena.successors(vertex);
            for (std::size_t k = 0; k < successors.size(); ++k) {
                const std::size_t newe = game.arena.first_out_edge(vertex) + k;
                double newval = game.weight[newe];
                const auto &reach = game.reach_through(vertex, successors[k]);
                for (const auto &[TARGET, PROB] : reach) {
                    newval += PROB * game.discount[newe] * sol[TARGET];
                }
                if (oldval + 1e-6 < newval) {
                    strategy[vertex] = newe;
                    switches++;
                }
            }
        }
    }
}

int StochasticDiscountedStrategySolver::count_player_edges(const FlatGame &game) {
    int edges = 0;
    for (const auto vertex : game.player_vertices) {
        if (game.arena.owner(vertex) == 0) {
            edges++;
        } else {
            edges += static_cast<int>(game.arena.successors(vertex).size());
        }
    }
    return edges;
}

void StochasticDiscountedStrategySolver::calculate_obj_coefficients(const FlatGame &game,
                                                                    std::vector<double> &obj_coeff,
                                                                    std::vector<double> &var_up,
                                                                    std::vector<double> &var_low) {
    obj_coeff.resize(num_real_vertices);
    var_up.resize(num_real_vertices);
    var_low.resize(num_real_vertices);

    for (const auto vertex : game.player_vertices) {
        obj_coeff[matrixMap[vertex]] = -1;
        var_up[matrixMap[vertex]] = std::numeric_limits<double>::infinity();
        var_low[matrixMap[vertex]] = -std::numeric_limits<double>::infinity();
    }
}

int StochasticDiscountedStrategySolver::setup_matrix_rows(const FlatGame &game,
                                                          std::vector<std::vector<double>> &matrix_coeff,
                                                          std::vector<double> &obj_coeff_up,
                                                          std::vector<double> &obj_coeff_low) {
    int row = 0;
    for (const auto vertex : game.player_vertices) {
        std::fill(matrix_coeff[row].begin(), matrix_coeff[row].end(), 0.0);
        if (game.arena.owner(vertex) == 0) {
            const std::size_t curre = strategy[vertex];
            obj_coeff_up[row] = game.weight[curre];
            obj_coeff_low[row] = game.weight[curre];
            const auto &reach = game.reach_through(vertex, game.target(vertex, curre));
            matrix_coeff[row][matrixMap[vertex]] = 1.0;
            for (const auto &[TARGET, PROB] : reach) {
                if (TARGET == vertex) {
                    matrix_coeff[row][matrixMap[TARGET]] = 1.0 - PROB * game.discount[curre];
                } else {
                    matrix_coeff[row][matrixMap[TARGET]] = -1.0 * PROB * game.discount[curre];
                }
            }
            row++;
        } else {
            const auto successors = game.arena.successors(vertex);
            for (std::size_t k = 0; k < successors.size(); ++k) {
                const std::size_t curre = game.arena.first_out_edge(vertex) + k;
                obj_coeff_up[row] = game.weight[curre];
                obj_coeff_low[row] = -std::numeric_limits<double>::infinity();
                const auto &reach = game.reach_through(vertex, successors[k]);
                matrix_coeff[row][matrixMap[vertex]] = 1.0;
                for (const auto &[TARGET, PROB] : reach) {
                    if (TARGET == vertex) {
                        matrix_coeff[row][matrixMap[TARGET]] = 1.0 - PROB * game.discount[curre];
                    } else {
                        matrix_coeff[row][matrixMap[TARGET]] = -1.0 * PROB * game.discount[curre];
                    }
                }
                row++;
            }
        }
    }
    return row;
}

void StochasticDiscountedStrategySolver::solve_simplex(const std::vector<std::vector<double>> &matrix_coeff,
                                                       const std::vector<double> &obj_coeff_low,
                                                       const std::vector<double> &obj_coeff_up,
                                                       const std::vector<double> &var_low,
                                                       const std::vector<double> &var_up,
                                                       const std::vector<double> &n_obj_coeff,
                                                       std::vector<double> &sol_vec,
                                                       double &obj) {
    Simplex solver(matrix_coeff, obj_coeff_low, obj_coeff_up, var_low, var_up, n_obj_coeff);
    while (solver.calculate_simplex()) {
    }
    lpiter += solver.get_pivot_count();
    solver.get_full_results(sol_vec, obj, true);
}

auto StochasticDiscountedStrategySolver::solve(const graphs_t &graph) -> StrategySolutionType {
    LGG_INFO("Starting Strategy Improvement solver for stochastic discounted game");

    StrategySolutionType solution;
    if (boost::num_vertices(graph) == 0) {
        LGG_WARN("Empty graph provided");
        return solution;
    }

    switches = 0;
    iterations = 0;
    lpiter = 0;
    const FlatGame game(graph); // copies the graph once

    // LP columns: the player vertices in increasing order; the rest are never used.
    const std::size_t num_vertices = game.arena.num_vertices();
    matrixMap.assign(num_vertices, 0);
    for (std::size_t i = 0; i < game.player_vertices.size(); ++i) {
        matrixMap[game.player_vertices[i]] = i;
    }
    // Player 0 starts with its first move; other entries are never read.
    strategy.assign(num_vertices, 0);
    sol.assign(num_vertices, 0.0);
    for (const auto vertex : game.player_vertices) {
        if (game.arena.owner(vertex) == 0) {
            strategy[vertex] = game.arena.first_out_edge(vertex);
        }
    }

    int edges = count_player_edges(game);
    num_real_vertices = static_cast<int>(game.player_vertices.size());

    std::vector<std::vector<double>> matrix_coeff(edges, std::vector<double>(num_real_vertices));
    std::vector<double> obj_coeff_up(edges);
    std::vector<double> obj_coeff_low(edges);
    std::vector<double> obj_coeff;
    std::vector<double> var_up;
    std::vector<double> var_low;

    calculate_obj_coefficients(game, obj_coeff, var_up, var_low);

    setup_matrix_rows(game, matrix_coeff, obj_coeff_up, obj_coeff_low);

    std::vector<double> n_obj_coeff(num_real_vertices);
    for (std::size_t i = 0; i < n_obj_coeff.size(); ++i) {
        n_obj_coeff[i] = obj_coeff[i] * (-1);
    }

    double obj = 0;
    std::vector<double> sol_vec(num_real_vertices);
    solve_simplex(matrix_coeff, obj_coeff_low, obj_coeff_up, var_low, var_up, n_obj_coeff, sol_vec, obj);

    for (size_t i = 0; i < sol_vec.size(); ++i) {
        sol[game.player_vertices[i]] = sol_vec[i];
    }

    double old_obj = obj - 1;

    while (old_obj < obj) {
        iterations++;
        old_obj = obj;
        switch_str(game);

        setup_matrix_rows(game, matrix_coeff, obj_coeff_up, obj_coeff_low);

        solve_simplex(matrix_coeff, obj_coeff_low, obj_coeff_up, var_low, var_up, n_obj_coeff, sol_vec, obj);

        for (size_t i = 0; i < sol_vec.size(); ++i) {
            sol[game.player_vertices[i]] = sol_vec[i];
        }
    }

    // Report only player 0's moves: the LP gives player 1 no strategy.
    std::vector<int> moves(num_vertices, -1);
    for (const auto vertex : game.player_vertices) {
        if (game.arena.owner(vertex) == 0) {
            moves[vertex] = static_cast<int>(game.target(vertex, strategy[vertex]));
        }
    }
    set_solution(game, sol, moves, solution);

    solution.set_statistic("iterations", iterations);
    solution.set_statistic("switches", switches);
    solution.set_statistic("lp_pivots", lpiter);
    return solution;
}

} // namespace stochastic_discounted
} // namespace ggg
