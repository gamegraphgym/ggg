#include "libggg/parity/solvers/recursive_arena.hpp"
#include "libggg/parity/parser.hpp"
#include "libggg/utils/solver_wrapper.hpp"

using namespace ggg::parity;

GGG_GAME_SOLVER_MAIN(graph::Graph, graph::parse, graph::StandardValidator, RecursiveArenaParitySolver)
