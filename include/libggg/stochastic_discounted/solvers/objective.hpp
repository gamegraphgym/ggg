#pragma once

#include "libggg/solutions/statistics.hpp"
#include "libggg/solvers/solver.hpp"
#include "libggg/stochastic_discounted/graph.hpp"
#include "libggg/stochastic_discounted/solvers/flat_game.hpp"
#include "libggg/utils/simplex.hpp"
#include <cstddef>
#include <vector>

namespace ggg {
namespace stochastic_discounted {

using ObjectiveSolutionType = ggg::solutions::WithStatistics<ggg::solutions::RSQSolution<graph::Graph>>;

/**
 * @brief Objective Improvement solver for stochastic discounted games
 *
 * Implementation of the novel objective improvement approach described in
 * @cite DBLP:journals/corr/DellErbaDS24. This algorithm builds constraint systems using
 * every edge to define inequations and updates the objective function by
 * considering strategy edges for both players.
 *
 * Statistics: `iterations` (objective improvements), `switches` (moves changed), `stales` (objectives that did
 * not change the strategy) and `lp_pivots` (simplex pivots, both phases).
 *
 * The game is copied once into a FlatGame (flat_game.hpp); the iterations never walk the graph.
 *
 * Moves are compared relative to the size of their terms (1e-9), but never more finely than the LP's rounding
 * (1e-12 of the largest value): a move is better, equal (stale) or worse by more than that, and the loop stops when
 * every strategy move is tight. The result is the value of the final strategies, evaluated by iterating their
 * equations from 0 to a fixed point, as the value solver does; it is checked against the optimality equations (to
 * 1e-6 relative to each vertex's terms), and where the LP misjudged a move solve() throws std::runtime_error
 * rather than return a wrong answer.
 */
class StochasticDiscountedObjectiveSolver : public ggg::solvers::Solver<graph::Graph, ObjectiveSolutionType> {
  public:
    auto solve(const graph::Graph &graph) -> ObjectiveSolutionType override;
    std::string get_name() const override { return "Objective improvement Stochastic Discounted Game Solver"; }

  private:
    bool switch_str(const FlatGame &game, double floor);
    int setup_matrix_rows(const FlatGame &game,
                          std::vector<std::vector<double>> &matrix_coeff,
                          std::vector<double> &obj_coeff_up,
                          std::vector<double> &obj_coeff_low,
                          std::vector<double> &var_up,
                          std::vector<double> &var_low);

    void calculate_obj_coefficients(const FlatGame &game,
                                    std::vector<double> &obj_coeff);

    void solve_simplex(Simplex &solver,
                       std::vector<double> &sol,
                       double &obj);

    uint switches;
    uint iterations;
    uint stales;
    int num_real_vertices;
    std::vector<std::size_t> matrixMap; // vertex -> LP column (player vertices first)
    std::vector<std::size_t> strategy;  // player vertex -> edge id of its move
    std::vector<double> sol;            // vertex -> value
    std::vector<double> obj_coeff;
    double cff;
};

} // namespace stochastic_discounted
} // namespace ggg
