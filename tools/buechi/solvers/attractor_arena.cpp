#include "libggg/buechi/solvers/attractor_arena.hpp"
#include "libggg/buechi/validator.hpp"
#include "libggg/parity/parser.hpp"
#include "libggg/utils/solver_wrapper.hpp"

GGG_GAME_SOLVER_MAIN(ggg::parity::graph::Graph,
                     ggg::parity::graph::parse,
                     ggg::buechi::StandardValidator,
                     ggg::buechi::AttractorArenaSolver)
