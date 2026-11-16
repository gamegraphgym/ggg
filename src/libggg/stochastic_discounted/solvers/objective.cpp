#include "libggg/stochastic_discounted/solvers/objective.hpp"
#include "libggg/stochastic_discounted/solvers/solution.hpp"
#include "libggg/utils/logging.hpp"
#include <algorithm>
#include <cmath>
#include <limits>
#include <random>
#include <stdexcept>

namespace ggg {
namespace stochastic_discounted {

namespace g = ggg::stochastic_discounted::graph;
using graphs_t = g::Graph;

namespace {

constexpr double COMPARE_RELATIVE = 1e-9;   // move values closer than this, relative to their terms, are equal
constexpr double RESIDUAL_RELATIVE = 1e-6;  // the result must solve the optimality equations to this (relative)
constexpr double NOISE_RELATIVE = 1e-12;    // the LP's rounding, relative to the largest value (it mixes all rows)
constexpr std::size_t MAX_SWEEPS = 1000000; // bound on evaluating the final strategies

/// The value of @p edge at @p vertex under @p values, and the size of its terms, which bounds its rounding: tests
/// on it are relative to that, not to the game's largest value, which may lie in another part of the game.
struct MoveValue {
    double value = 0.0;
    double magnitude = 0.0;
};

MoveValue move_value(const FlatGame &game, const std::vector<double> &values, arena::Vertex vertex, std::size_t edge) {
    MoveValue move{game.weight[edge], std::abs(game.weight[edge])};
    for (const auto &[target, prob] : game.reach_through(vertex, game.target(vertex, edge))) {
        const double term = prob * game.discount[edge] * values[target];
        move.value += term;
        move.magnitude += std::abs(term);
    }
    return move;
}

/// How much @p a and @p b must differ to count as different: relative to their terms, but at least @p floor, the
/// LP's rounding, which is absolute (about 1e-16 where a value is 0).
double tolerance(const MoveValue &a, const MoveValue &b, double floor) {
    return std::max(COMPARE_RELATIVE * std::max(a.magnitude, b.magnitude), floor);
}

/// The LP's rounding for @p values: NOISE_RELATIVE times the largest value at a player vertex.
double noise_floor(const FlatGame &game, const std::vector<double> &values) {
    double scale = 0.0;
    for (const auto vertex : game.player_vertices) {
        scale = std::max(scale, std::abs(values[vertex]));
    }
    return NOISE_RELATIVE * scale;
}

} // namespace

bool StochasticDiscountedObjectiveSolver::switch_str(const FlatGame &game, double floor) {
    bool no_switch = true;
    for (const auto vertex : game.player_vertices) {
        const auto old_move = move_value(game, sol, vertex, strategy[vertex]);
        const auto first = game.arena.first_out_edge(vertex);
        for (std::size_t k = 0; k < game.arena.successors(vertex).size(); ++k) {
            const std::size_t new_edge = first + k;
            if (new_edge == strategy[vertex]) {
                continue;
            }
            const auto new_move = move_value(game, sol, vertex, new_edge);
            const double gain = game.arena.owner(vertex) == 0 ? new_move.value - old_move.value
                                                              : old_move.value - new_move.value;
            if (gain > tolerance(old_move, new_move, floor)) {
                strategy[vertex] = new_edge;
                switches++;
                no_switch = false;
            }
        }
    }
    return no_switch;
}

int StochasticDiscountedObjectiveSolver::setup_matrix_rows(
    const FlatGame &game,
    std::vector<std::vector<double>> &matrix_coeff,
    std::vector<double> &obj_coeff_up,
    std::vector<double> &obj_coeff_low,
    std::vector<double> &var_up,
    std::vector<double> &var_low) {
    int row = 0;
    var_up.resize(num_real_vertices);
    var_low.resize(num_real_vertices);
    for (size_t i = 0; i < num_real_vertices; ++i) {
        var_low[i] = -1e100;
        var_up[i] = 1e100;
    }

    for (const auto vertex : game.player_vertices) {
        const auto successors = game.arena.successors(vertex);
        for (std::size_t k = 0; k < successors.size(); ++k) {
            std::fill(matrix_coeff[row].begin(), matrix_coeff[row].end(), 0.0);
            const std::size_t curre = game.arena.first_out_edge(vertex) + k;
            if (game.arena.owner(vertex) == 0) {
                obj_coeff_up[row] = std::numeric_limits<double>::infinity();
                obj_coeff_low[row] = game.weight[curre];
            } else {
                obj_coeff_up[row] = game.weight[curre];
                obj_coeff_low[row] = -std::numeric_limits<double>::infinity();
            }
            const auto &reach = game.reach_through(vertex, successors[k]);
            matrix_coeff[row][matrixMap[vertex]] = 1.0;
            for (const auto &[target, prob] : reach) {
                if (target == vertex) {
                    matrix_coeff[row][matrixMap[target]] =
                        1.0 - prob * game.discount[curre];
                } else {
                    matrix_coeff[row][matrixMap[target]] =
                        -prob * game.discount[curre];
                }
            }
            row++;
        }
    }
    return row;
}

void StochasticDiscountedObjectiveSolver::calculate_obj_coefficients(
    const FlatGame &game,
    std::vector<double> &obj_coeff) {
    cff = 0.0;
    std::fill(obj_coeff.begin(), obj_coeff.end(), 0.0);

    for (const auto vertex : game.player_vertices) {
        const std::size_t curre = strategy[vertex];
        const auto &reach = game.reach_through(vertex, game.target(vertex, curre));

        if (game.arena.owner(vertex) == 0) {
            obj_coeff[matrixMap[vertex]] += 1.0;
            for (const auto &[target, prob] : reach) {
                obj_coeff[matrixMap[target]] +=
                    -prob * game.discount[curre];
            }
            cff += -game.weight[curre];
        } else {
            obj_coeff[matrixMap[vertex]] += -1.0;
            for (const auto &[target, prob] : reach) {
                obj_coeff[matrixMap[target]] +=
                    prob * game.discount[curre];
            }
            cff += game.weight[curre];
        }
    }
}

void StochasticDiscountedObjectiveSolver::solve_simplex(
    Simplex &solver,
    std::vector<double> &sol_vec,
    double &obj) {
    while (solver.calculate_simplex()) {
    }
    solver.get_full_results(sol_vec, obj, true);
}

auto StochasticDiscountedObjectiveSolver::solve(const graphs_t &graph)
    -> ObjectiveSolutionType {
    LGG_INFO("Starting objective improvement solver for stochastic discounted game");

    ObjectiveSolutionType solution;
    if (boost::num_vertices(graph) == 0) {
        LGG_WARN("Empty graph provided");
        return solution;
    }

    switches = 0;
    iterations = 0;
    const FlatGame game(graph); // copies the graph once
    stales = 0;

    // LP columns: the player vertices in increasing order.
    const std::size_t num_vertices = game.arena.num_vertices();
    matrixMap.assign(num_vertices, 0);
    for (std::size_t i = 0; i < game.player_vertices.size(); ++i) {
        matrixMap[game.player_vertices[i]] = i;
    }

    // Every player vertex starts with its first move.
    strategy.assign(num_vertices, 0);
    sol.assign(num_vertices, 0.0);
    obj_coeff.clear();
    for (const auto vertex : game.player_vertices) {
        strategy[vertex] = game.arena.first_out_edge(vertex);
    }

    int edges = 0;
    for (const auto vertex : game.player_vertices) {
        edges += static_cast<int>(game.arena.successors(vertex).size());
    }

    num_real_vertices = static_cast<int>(game.player_vertices.size());

    std::vector<std::vector<double>> matrix_coeff(
        edges, std::vector<double>(num_real_vertices));
    std::vector<double> obj_coeff_up(edges);
    std::vector<double> obj_coeff_low(edges);
    obj_coeff.resize(num_real_vertices);
    std::vector<double> var_up;
    std::vector<double> var_low;

    setup_matrix_rows(game, matrix_coeff, obj_coeff_up, obj_coeff_low, var_up,
                      var_low);

    calculate_obj_coefficients(game, obj_coeff);
    std::vector<double> n_obj_coeff(num_real_vertices);
    for (std::size_t i = 0; i < n_obj_coeff.size(); ++i) {
        n_obj_coeff[i] = obj_coeff[i] * (-1);
    }

    double obj = 0.0;
    std::vector<double> sol_vec(num_real_vertices);
    Simplex solver(matrix_coeff, obj_coeff_low, obj_coeff_up, var_low, var_up,
                   n_obj_coeff);
    solve_simplex(solver, sol_vec, obj);

    for (size_t i = 0; i < sol_vec.size(); ++i) {
        sol[game.player_vertices[i]] = sol_vec[i];
    }
    obj = 0.0;
    for (size_t i = 0; i < sol_vec.size(); ++i) {
        obj += obj_coeff[i] * sol_vec[i];
    }

    bool stale = false;
    // player vertex -> edge ids of its stale moves
    std::vector<std::vector<std::size_t>> stale_str(num_vertices);
    std::mt19937 gen(1); // fixed seed: stale switches stay random, but a game takes the same path on every run

    // Optimal once every strategy move is tight: the objective, the sum of their slacks, is 0. Tested per vertex,
    // relative to the move's terms (an absolute bound on the sum drowns in rounding at large values).
    double floor = noise_floor(game, sol);
    const auto tight = [&] {
        return std::all_of(game.player_vertices.begin(), game.player_vertices.end(), [&](auto vertex) {
            const auto move = move_value(game, sol, vertex, strategy[vertex]);
            return std::abs(move.value - sol[vertex]) <=
                   std::max(COMPARE_RELATIVE * std::max(move.magnitude, std::abs(sol[vertex])), floor);
        });
    };
    while (!stale && !tight()) {
        stale = switch_str(game, floor);

        if (stale) {
            stales++;
            LGG_TRACE("STALE: obj=", obj, " cff=", cff);

            int nr_stale_vertices = 0;
            for (const auto vertex : game.player_vertices) {
                stale_str[vertex].clear();
                const auto old_move = move_value(game, sol, vertex, strategy[vertex]);
                const auto first = game.arena.first_out_edge(vertex);
                for (std::size_t k = 0; k < game.arena.successors(vertex).size(); ++k) {
                    const std::size_t new_edge = first + k;
                    if (new_edge == strategy[vertex]) {
                        continue;
                    }
                    const auto new_move = move_value(game, sol, vertex, new_edge);
                    if (std::abs(old_move.value - new_move.value) <= tolerance(old_move, new_move, floor)) {
                        stale_str[vertex].push_back(new_edge); // neither better nor worse, by switch_str's test
                    }
                }
                if (!stale_str[vertex].empty()) {
                    ++nr_stale_vertices;
                }
            }

            if (nr_stale_vertices > 0) {
                std::bernoulli_distribution dist(0.5);

                std::vector<bool> draws(nr_stale_vertices);
                bool has_true = false;
                for (int i = 0; i < nr_stale_vertices - 1; ++i) {
                    draws[i] = dist(gen);
                    if (draws[i]) {
                        has_true = true;
                    }
                }
                draws[nr_stale_vertices - 1] = has_true ? dist(gen) : true;
                std::shuffle(draws.begin(), draws.end(), gen);

                int swi = 0;
                for (const auto vertex : game.player_vertices) {
                    const auto &lst = stale_str[vertex];
                    if (!lst.empty()) {
                        if (draws[swi]) {
                            stale = false;
                            std::uniform_int_distribution<> dist_choice(
                                0, static_cast<int>(lst.size() - 1));
                            int choice = dist_choice(gen);
                            strategy[vertex] = lst[choice];
                        }
                        ++swi;
                    }
                }
            }
        } else {
            iterations++;
            for (const auto vertex : game.player_vertices) {
                stale_str[vertex].clear();
            }
        }

        calculate_obj_coefficients(game, obj_coeff);
        for (std::size_t i = 0; i < n_obj_coeff.size(); ++i) {
            n_obj_coeff[i] = obj_coeff[i] * (-1);
        }

        // Use solver reuse pattern instead of full reconstruction
        solver.update_objective_row(n_obj_coeff);
        solver.normalize_objective_row();
        while (solver.calculate_simplex()) {
        }
        solver.get_full_results(sol_vec, obj, true);

        for (size_t i = 0; i < sol_vec.size(); ++i) {
            sol[game.player_vertices[i]] = sol_vec[i];
        }
        obj = 0.0;
        for (size_t i = 0; i < sol_vec.size(); ++i) {
            obj += obj_coeff[i] * sol_vec[i];
        }
        floor = noise_floor(game, sol);
    }

    // The values of the final strategies, by iterating their equations from 0 to a fixed point, as the value
    // solver does: the LP's values carry its global rounding (e.g. -1e-16 where the value is 0, which would give the
    // vertex to player 1); these carry only each equation's own.
    std::fill(sol.begin(), sol.end(), 0.0);
    for (std::size_t sweep = 0;; ++sweep) {
        double change = 0.0;
        for (const auto vertex : game.player_vertices) {
            const double value = move_value(game, sol, vertex, strategy[vertex]).value;
            change = std::max(change, std::abs(value - sol[vertex]));
            sol[vertex] = value;
        }
        if (change == 0.0) {
            break;
        }
        if (sweep == MAX_SWEEPS) {
            throw std::runtime_error("Objective improvement: evaluating the final strategies did not converge");
        }
    }

    // The loop's tests read the LP's values, which the simplex only approximates: check that these values solve the
    // optimality equations, so that a strategy the LP misjudged is an error rather than a wrong answer.
    floor = noise_floor(game, sol);
    for (const auto vertex : game.player_vertices) {
        const bool maximise = game.arena.owner(vertex) == 0;
        MoveValue best{maximise ? -std::numeric_limits<double>::infinity() : std::numeric_limits<double>::infinity()};
        const auto first = game.arena.first_out_edge(vertex);
        for (std::size_t k = 0; k < game.arena.successors(vertex).size(); ++k) {
            const auto move = move_value(game, sol, vertex, first + k);
            if (maximise ? move.value > best.value : move.value < best.value) {
                best = move;
            }
        }
        if (std::abs(best.value - sol[vertex]) >
            std::max(RESIDUAL_RELATIVE * std::max(best.magnitude, std::abs(sol[vertex])), floor)) {
            throw std::runtime_error("Objective improvement: the values do not solve the optimality equations "
                                     "(numerical failure of the LP); use the value or strategy solver");
        }
    }

    std::vector<int> moves(num_vertices, -1);
    for (const auto vertex : game.player_vertices) {
        moves[vertex] = static_cast<int>(game.target(vertex, strategy[vertex]));
    }
    set_solution(game, sol, moves, solution);

    solution.set_statistic("iterations", iterations);
    solution.set_statistic("switches", switches);
    solution.set_statistic("stales", stales);
    solution.set_statistic("lp_pivots", solver.get_pivot_count());
    return solution;
}

} // namespace stochastic_discounted
} // namespace ggg
