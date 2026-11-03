#include "libggg/parity/solvers/recursive_bdd.hpp"
#include "libggg/parity/input.hpp"
#include "libggg/utils/solver_wrapper.hpp"

using namespace ggg::parity;

GGG_GAME_SOLVER_MAIN(Input, parse_input, InputValidator, RecursiveBddParitySolver)
