#pragma once

// Simplex utility moved from solvers/Simplex.hpp into the public library
// Full implementation copied from solvers/Simplex.hpp; kept non-namespaced to
// minimize API changes for existing code.

#include "libggg/utils/logging.hpp"
#include <algorithm>
#include <cmath>
#include <cstddef>
#include <iomanip>
#include <iostream>
#include <limits>
#include <map>
#include <stdexcept>
#include <vector>

/**
 * @brief Dense tableau simplex for maximising obj_coeff . x under row and box bounds.
 *
 * Two-phase: the constructor finds a feasible basis (phase 1, throws if the LP is infeasible) and
 * sets up the objective; calculate_simplex() then pivots until optimal (phase 2). Degenerate pivots
 * switch to Bland's rule, so the method terminates. Each pivot takes O(m * n) time for m constraints and n
 * columns, on an O(m * n) tableau; the number of pivots can be exponential in the worst case.
 */
class Simplex {
  public:
    Simplex(const std::vector<std::vector<double>> &matrix_coeff,
            const std::vector<double> &obj_coeff_low,
            const std::vector<double> &obj_coeff_up,
            const std::vector<double> &var_low,
            const std::vector<double> &var_up,
            const std::vector<double> &obj_coeff) {
        origVars = obj_coeff.size();
        int m = obj_coeff_low.size();
        // Step 1: Normalize RHS by flipping negative inequalities
        numVariables = origVars + 1; // x'_i plus shared W
        int w_index = origVars;
        numConstraints = 0;
        std::vector<std::vector<double>> constraints;
        std::vector<double> rhs;
        std::vector<double> slack_signs;
        // Step 2: Apply substitution x_i = x'_i - W to general constraints
        for (int i = 0; i < m; ++i) {
            if (std::isfinite(obj_coeff_low[i])) {
                double rhs_val = obj_coeff_low[i];
                std::vector<double> row(numVariables, 0.0);
                for (int j = 0; j < origVars; ++j) {
                    double aij = matrix_coeff[i][j];
                    row[j] = aij;
                    row[w_index] -= aij;
                }
                if (rhs_val < 0) {
                    for (double &val : row) {
                        val *= -1;
                    }
                    rhs_val *= -1;
                    slack_signs.push_back(+1.0);
                } else {
                    slack_signs.push_back(-1.0);
                }
                constraints.push_back(row);
                rhs.push_back(rhs_val);
                ++numConstraints;
            }
            if (std::isfinite(obj_coeff_up[i])) {
                double rhs_val = obj_coeff_up[i];
                std::vector<double> row(numVariables, 0.0);

                for (int j = 0; j < origVars; ++j) {
                    double aij = matrix_coeff[i][j];
                    row[j] = aij;
                    row[w_index] -= aij;
                }
                if (rhs_val < 0) {
                    for (double &val : row) {
                        val *= -1;
                    }
                    rhs_val *= -1;
                    slack_signs.push_back(-1.0);
                } else {
                    slack_signs.push_back(+1.0);
                }
                constraints.push_back(row);
                rhs.push_back(rhs_val);
                ++numConstraints;
            }
        }
        // Step 2 continued: Apply substitution to box constraints
        for (int i = 0; i < origVars; ++i) {
            if (std::isfinite(var_low[i])) {
                double rhs_val = var_low[i];
                std::vector<double> row(numVariables, 0.0);
                row[i] = -1.0;
                row[w_index] += 1.0;
                if (rhs_val < 0) {
                    for (double &val : row) {
                        val *= -1;
                    }
                    rhs_val *= -1;
                    slack_signs.push_back(+1.0);
                } else {
                    slack_signs.push_back(-1.0);
                }
                constraints.push_back(row);
                rhs.push_back(rhs_val);
                ++numConstraints;
            }
            if (std::isfinite(var_up[i])) {
                double rhs_val = var_up[i];
                std::vector<double> row(numVariables, 0.0);
                row[i] = +1.0;
                row[w_index] -= 1.0;

                if (rhs_val < 0) {
                    for (double &val : row) {
                        val *= -1;
                    }
                    rhs_val *= -1;
                    slack_signs.push_back(-1.0);
                } else {
                    slack_signs.push_back(+1.0);
                }

                constraints.push_back(row);
                rhs.push_back(rhs_val);
                ++numConstraints;
            }
        }
        // Step 3: Add slack variables and Step 4: add artificial variables (if needed)
        int extra_cols = 0;
        std::vector<bool> add_artificial(numConstraints, false);
        for (int i = 0; i < numConstraints; ++i) {
            if (slack_signs[i] < 0.0) {
                add_artificial[i] = true;
                extra_cols++;
                artificialVar++;
            }
        }
        int total_cols = numVariables + numConstraints + extra_cols + 1; // variables + slacks + artificial + RHS
        tableau.resize(numConstraints + 1, std::vector<double>(total_cols, 0.0));
        basis.resize(numConstraints);
        int artificial_offset = numVariables + numConstraints;
        int artificial_index = 0;
        for (int i = 0; i < numConstraints; ++i) {
            // Fill transformed constraint coefficients
            for (int j = 0; j < numVariables; ++j) {
                tableau[i][j] = constraints[i][j];
            }
            // Always insert the slack variable with its correct sign
            tableau[i][numVariables + i] = slack_signs[i];
            // Insert artificial variable only if required
            if (add_artificial[i]) {
                tableau[i][artificial_offset + artificial_index] = +1.0;
                basis[i] = artificial_offset + artificial_index;
                artificial_index++;
            } else {
                basis[i] = numVariables + i;
            }
            // RHS
            tableau[i].back() = rhs[i];
        }
        // Phase 1: maximise -(sum of artificials) to reach a feasible basis.
        for (int col = artificial_offset; col < total_cols - 1; ++col) {
            tableau[numConstraints][col] = 1.0;
        }
        normalize_objective_row();
        const double scale = 1.0 - tableau[numConstraints].back(); // 1 + initial sum of artificials
        while (calculate_simplex()) {
        }
        if (tableau[numConstraints].back() < -1e-9 * scale) {
            throw std::runtime_error("Simplex: LP is infeasible");
        }
        // Artificials still basic are at zero: pivot each out on its row's largest non-artificial entry.
        // A row without one is redundant and keeps its artificial, whose column is purged below.
        for (int i = 0; i < numConstraints; ++i) {
            if (basis[i] < artificial_offset) {
                continue;
            }
            int pivot_col = -1;
            for (int col = 0; col < artificial_offset; ++col) {
                if (std::fabs(tableau[i][col]) > 1e-8 &&
                    (pivot_col == -1 || std::fabs(tableau[i][col]) > std::fabs(tableau[i][pivot_col]))) {
                    pivot_col = col;
                }
            }
            tableau[i].back() = 0.0;
            if (pivot_col != -1) {
                perform_pivot(i, pivot_col);
            }
        }
        purge_artificial_columns();
        // Phase 2 starts from this feasible basis with the original objective.
        update_objective_row(obj_coeff);
        normalize_objective_row();
    }

    /// Pivots performed so far, in both phases.
    std::size_t get_pivot_count() const { return pivotCount; }

    void perform_pivot(int pivot_row, int pivot_col) {
        ++pivotCount;
        int total_cols = tableau[0].size();
        double pivot_element = tableau[pivot_row][pivot_col];
        if (std::fabs(pivot_element) < 1e-8) {
            throw std::runtime_error("Invalid pivot: element too close to zero");
        }
        // Step 1: Normalize the pivot row
        for (int col = 0; col < total_cols; ++col) {
            tableau[pivot_row][col] /= pivot_element;
        }
        // Step 2: Eliminate pivot column from all other rows
        for (int row = 0; row < tableau.size(); ++row) {
            if (row == pivot_row) {
                continue;
            }
            double factor = tableau[row][pivot_col];
            for (int col = 0; col < total_cols; ++col) {
                tableau[row][col] -= factor * tableau[pivot_row][col];
            }
        }
        // Step 3: Update basis
        basis[pivot_row] = pivot_col;
    }

    /// One pivot: Dantzig's rule, or Bland's rule after a degenerate pivot, which rules out cycling.
    /// Returns false at the optimum; throws if the LP is unbounded.
    auto calculate_simplex() -> bool {
        int total_cols = tableau[0].size();
        int pivot_col = -1;
        for (int col = 0; col < total_cols - 1 && !(bland && pivot_col != -1); ++col) {
            if (tableau[numConstraints][col] < -1e-7 &&
                (pivot_col == -1 || tableau[numConstraints][col] < tableau[numConstraints][pivot_col])) {
                pivot_col = col;
            }
        }
        if (pivot_col == -1) {
            return false; // Optimal
        }
        // Ratio test; ties go to the row whose basic variable has the smallest index
        int pivot_row = -1;
        double min_ratio = 0.0;
        for (int i = 0; i < numConstraints; ++i) {
            double coeff = tableau[i][pivot_col];
            if (coeff > 1e-8) {
                double ratio = tableau[i].back() / coeff;
                if (pivot_row == -1 || ratio < min_ratio || (ratio == min_ratio && basis[i] < basis[pivot_row])) {
                    min_ratio = ratio;
                    pivot_row = i;
                }
            }
        }
        if (pivot_row == -1) {
            throw std::runtime_error("Simplex: LP is unbounded");
        }
        bland = min_ratio <= 0.0; // a cycle consists of degenerate pivots only
        perform_pivot(pivot_row, pivot_col);
        return true;
    }

    void get_full_results(std::vector<double> &x_out, double &objective, bool use_original_variables) const {
        int total_variables = tableau[0].size() - 1; // excludes RHS
        x_out.resize(use_original_variables ? numVariables - 1 : total_variables);
        // Initialize all variables to 0
        for (double &i : x_out) {
            i = 0.0;
        }
        // Step 1: Extract basic variable values
        std::vector<double> x_full;
        x_full.resize(total_variables);
        for (int i = 0; i < total_variables; ++i) {
            x_full[i] = 0.0;
        }
        for (int i = 0; i < numConstraints; ++i) {
            int var_index = basis[i];
            if (var_index < total_variables) {
                x_full[var_index] = tableau[i].back();
            }
        }
        // Step 2: If requested, transform back to original variables: x_i = x'_i - W
        if (use_original_variables) {
            double w = x_full[numVariables - 1]; // shared W is last among x'_i
            for (int i = 0; i < numVariables - 1; ++i) {
                x_out[i] = x_full[i] - w;
            }
        } else {
            // Otherwise return raw tableau variable values
            for (int i = 0; i < total_variables; ++i) {
                x_out[i] = x_full[i];
            }
        }
        // Objective value
        objective = tableau[numConstraints].back();
    }

    void update_objective_row(const std::vector<double> &new_obj_coeff) {
        int w_index = origVars;
        int total_cols = tableau[0].size();
        // Clear current objective row (excluding RHS)
        for (int j = 0; j < total_cols - 1; ++j) {
            tableau[numConstraints][j] = 0.0;
        }
        // Apply new objective coefficients for transformed variables
        for (int j = 0; j < origVars; ++j) {
            double cj = new_obj_coeff[j];
            tableau[numConstraints][j] = -cj;       // x'_j gets -c_j
            tableau[numConstraints][w_index] += cj; // shared W gets +c_j
        }
        // Reset objective RHS for canonicalization
        tableau[numConstraints].back() = 0.0;
    }

    void normalize_objective_row() {
        int total_cols = tableau[0].size();
        for (int i = 0; i < numConstraints; ++i) {
            int basic_var = basis[i];
            double coeff = tableau[numConstraints][basic_var];
            if (std::fabs(coeff) < 1e-12) {
                continue;
            }
            double factor = coeff;
            for (int col = 0; col < total_cols; ++col) {
                tableau[numConstraints][col] -= factor * tableau[i][col];
            }
        }
        for (int col = 0; col < total_cols; ++col) {
            if (std::fabs(tableau[numConstraints][col]) < 1e-12) {
                tableau[numConstraints][col] = 0.0;
            }
        }
    }

    void purge_artificial_columns() {
        int artificial_offset = numVariables + numConstraints;
        int total_cols = tableau[0].size();
        int total_rows = tableau.size();
        // Clear each artificial column across all rows
        for (int col = artificial_offset; col < total_cols - 1; ++col) {
            for (int row = 0; row < total_rows; ++row) {
                tableau[row][col] = 0.0;
            }
        }
    }

  private:
    std::vector<std::vector<double>> tableau;
    std::vector<int> basis;
    int numConstraints;
    int numVariables;
    double pivotValue = 0.0;
    int artificialVar = 0;
    int origVars;
    bool bland = false; // the last pivot was degenerate: choose the next one by Bland's rule
    std::size_t pivotCount = 0;
};