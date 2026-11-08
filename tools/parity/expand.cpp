// ggg_parity_expand: the explicit parity game of a symbolic one (AIGER safety game or extended-HOA parity game),
// written in DOT for the explicit solvers. Vertex "init" is the start; see ggg::arena::expand().

#include "libggg/arena/round_explicit.hpp"
#include "libggg/arena/sylvan_options.hpp"
#include "libggg/arena/sylvan_session.hpp"
#include "libggg/parity/aiger_game.hpp"
#include "libggg/parity/hoa_game.hpp"
#include "libggg/parity/input.hpp"
#include <boost/program_options.hpp>
#include <iostream>
#include <string>
#include <type_traits>
#include <variant>

int main(int argc, char *argv[]) {
    namespace po = boost::program_options;
    using namespace ggg;
    po::options_description options("Usage: ggg_parity_expand <input> [options]\n"
                                    "Writes the explicit parity game of an AIGER safety game or an extended-HOA parity\n"
                                    "game in DOT; player 0 wins vertex \"init\" iff the game is realizable.\nOptions");
    options.add_options()("help,h", "Show this help")("input", po::value<std::string>(), "Input file (- for stdin)")(
        "output,o", po::value<std::string>()->default_value("-"), "Output file (- for stdout)");
    arena::SylvanOptions::add_options(options);
    po::positional_options_description positional;
    positional.add("input", 1);
    po::variables_map vm;
    try {
        po::store(po::command_line_parser(argc, argv).options(options).positional(positional).run(), vm);
        if (vm.count("help") != 0) {
            std::cout << options;
            return 0;
        }
        po::notify(vm);
        if (vm.count("input") == 0) {
            throw po::error("missing input");
        }
    } catch (const po::error &e) {
        std::cerr << "Error: " << e.what() << "\n"
                  << options;
        return 2;
    }
    try {
        const auto name = vm["input"].as<std::string>();
        const auto input = name == "-" ? parity::parse_input(std::cin) : parity::parse_input(name);
        if (std::holds_alternative<parity::graph::Graph>(*input)) {
            std::cerr << "Error: the input is a DOT or PGSolver game, which is explicit already\n";
            return 2;
        }
        std::visit([](const auto &game) { parity::InputValidator::validate(game); }, *input);
        parity::graph::Graph graph;
        const arena::SylvanSession session(vm["bdd-memory"].as<std::size_t>());
        session.run([&] {
            std::visit(
                [&](const auto &game) {
                    using Game = std::decay_t<decltype(game)>; // never a graph: refused above
                    if constexpr (std::is_same_v<Game, parity::aiger::Circuit>) {
                        graph = arena::expand(parity::aiger::make_game(game));
                    } else if constexpr (std::is_same_v<Game, parity::hoa::Automaton>) {
                        graph = arena::expand(parity::hoa::make_game(game));
                    }
                },
                *input);
        });
        const auto output = vm["output"].as<std::string>();
        if (output == "-") {
            parity::graph::write_dot(graph, std::cout);
        } else {
            parity::graph::write_dot(graph, output);
        }
        return 0;
    } catch (const graphs::ParseError &e) {
        std::cerr << "Parse error: " << e.what() << "\n";
        return 2;
    } catch (const graphs::GraphValidationError &e) {
        std::cerr << "Validation error: " << e.what() << "\n";
        return 3;
    } catch (const std::exception &e) {
        std::cerr << "Error: " << e.what() << "\n";
        return 1;
    }
}
