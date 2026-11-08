#pragma once

/**
 * @file solver_main.hpp
 * @brief GGG_PARITY_SOLVER_MAIN(Solver): the main function of an explicit parity solver's command line
 *
 * It reads DOT and PGSolver games (graph::parse()). Built with GGG_EXPAND_SYMBOLIC_INPUT (set by the CMake option
 * GGG_SYMBOLIC), it also reads AIGER and extended-HOA games and solves them expanded (ExpandingSolver), printing
 * their initial winner.
 */

#include "libggg/utils/solver_wrapper.hpp"

#ifdef GGG_EXPAND_SYMBOLIC_INPUT
#include "libggg/parity/input.hpp"
#include "libggg/parity/solvers/expanding.hpp"
#define GGG_PARITY_SOLVER_MAIN(Solver)                                                              \
    GGG_GAME_SOLVER_MAIN(ggg::parity::Input, ggg::parity::parse_input, ggg::parity::InputValidator, \
                         ggg::parity::ExpandingSolver<Solver>)
#else
#include "libggg/parity/parser.hpp"
#define GGG_PARITY_SOLVER_MAIN(Solver)                                                                                \
    GGG_GAME_SOLVER_MAIN(ggg::parity::graph::Graph, ggg::parity::graph::parse, ggg::parity::graph::StandardValidator, \
                         Solver)
#endif
