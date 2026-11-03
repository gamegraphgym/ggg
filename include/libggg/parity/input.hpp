#pragma once
#include "libggg/parity/aiger.hpp"
#include "libggg/parity/graph.hpp"
#include "libggg/parity/parser.hpp"
#include <fstream>
#include <iterator>
#include <memory>
#include <sstream>
#include <string>
#include <utility>
#include <variant>

namespace ggg {
namespace parity {

/**
 * @brief A parity game as parse_input() reads it: a graph, or an AIGER safety game, whose vertices it does not list
 *
 * A solver takes the latter as an arena::RoundGame: its vertices are the states of the circuit, exponentially many in
 * its latches. Only the BDD parity solver reads these formats; every other parity tool includes parser.hpp (DOT and
 * PGSolver) only.
 */
using Input = std::variant<graph::Graph, aiger::Circuit>;

/**
 * @brief Parse a parity game in DOT or PGSolver (graph::parse()) or AIGER format (aiger::parse()), chosen by content
 *
 * The input is AIGER if it starts with the header `aag ` or `aig `.
 */
inline std::shared_ptr<Input> parse_input(std::istream &in) {
    std::string text{std::istreambuf_iterator<char>(in), std::istreambuf_iterator<char>()};
    const bool is_aiger = text.starts_with("aag ") || text.starts_with("aig ");
    std::istringstream is(std::move(text));
    if (is_aiger) {
        return std::make_shared<Input>(std::move(*aiger::parse(is)));
    }
    return std::make_shared<Input>(std::move(*graph::parse(is)));
}

/** @brief Open `fn` (in binary mode, for binary AIGER) and forward to parse_input(std::istream&). */
inline std::shared_ptr<Input> parse_input(const std::string &fn) {
    std::ifstream file(fn, std::ios::binary);
    if (!file.is_open()) {
        throw std::ios_base::failure(std::string("Failed to open file: ") + fn);
    }
    return parse_input(file);
}

/// Validates each kind of Input: a graph by graph::StandardValidator, a circuit by aiger::SafetyGameValidator.
struct InputValidator {
    static void validate(const graph::Graph &graph) { graph::StandardValidator::validate(graph); }
    static void validate(const aiger::Circuit &circuit) { aiger::SafetyGameValidator::validate(circuit); }
};

} // namespace parity
} // namespace ggg
