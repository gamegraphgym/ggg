#pragma once

#include "libggg/solutions/statistics.hpp"
#include "libggg/solvers/solver.hpp"
#include "libggg/stochastic_discounted/graph.hpp"
#include "libggg/stochastic_discounted/solvers/flat_game.hpp"
#include <cstddef>
#include <vector>

namespace ggg {
namespace stochastic_discounted {

using StrategySolutionType = ggg::solutions::WithStatistics<ggg::solutions::RSQSolution<graph::Graph>>;

/**
 * @brief Strategy Improvement solver for stochastic discounted games
 *
 * Implementation of the strategy iteration algorithm for solving stochastic
 * discounted games based on @cite DBLP:journals/or/Howard60 and @cite DBLP:journals/corr/DellErbaDS24.
 * Uses linear programming to solve the value equations at each iteration.
 *
 * Statistics: `iterations` (strategy improvements), `switches` (moves changed) and `lp_pivots` (simplex pivots,
 * both phases, over all LPs solved).
 *
 * The game is copied once into a FlatGame (flat_game.hpp); the iterations never walk the graph.
 */
class StochasticDiscountedStrategySolver : public ggg::solvers::Solver<graph::Graph, StrategySolutionType> {
  public:
    auto solve(const graph::Graph &graph) -> StrategySolutionType override;
    [[nodiscard]] auto get_name() const -> std::string override { return "Strategy Improvement Stochastic Discounted Game Solver"; }

  private:
    void switch_str(const FlatGame &game);
    int setup_matrix_rows(const FlatGame &game,
                          std::vector<std::vector<double>> &matrix_coeff,
                          std::vector<double> &obj_coeff_up,
                          std::vector<double> &obj_coeff_low);

    void calculate_obj_coefficients(const FlatGame &game,
                                    std::vector<double> &obj_coeff,
                                    std::vector<double> &var_up,
                                    std::vector<double> &var_low);

    void solve_simplex(const std::vector<std::vector<double>> &matrix_coeff,
                       const std::vector<double> &obj_coeff_low,
                       const std::vector<double> &obj_coeff_up,
                       const std::vector<double> &var_low,
                       const std::vector<double> &var_up,
                       const std::vector<double> &n_obj_coeff,
                       std::vector<double> &sol,
                       double &obj);

    int count_player_edges(const FlatGame &game);

    uint switches;
    uint iterations;
    uint lpiter; // simplex pivots over all LPs solved
    int num_real_vertices;
    std::vector<std::size_t> matrixMap; // vertex -> LP column (player vertices first)
    const graph::Graph *graph_;
    std::vector<std::size_t> strategy; // player 0 vertex -> edge id of its move
    std::vector<double> sol;           // vertex -> value
    double oldcost;
    std::vector<double> obj_coeff;
};

} // namespace stochastic_discounted
} // namespace ggg
