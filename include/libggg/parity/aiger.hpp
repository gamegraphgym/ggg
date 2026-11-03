#pragma once

#include "libggg/graphs/graph_utilities.hpp"
#include "libggg/graphs/validator.hpp"
#include <cctype>
#include <charconv>
#include <cstddef>
#include <cstdint>
#include <fstream>
#include <ios>
#include <istream>
#include <iterator>
#include <memory>
#include <string>
#include <string_view>
#include <unordered_map>
#include <utility>
#include <vector>

namespace ggg {
namespace parity {
namespace aiger {

/**
 * @brief An and-inverter graph read from an AIGER file (format 1.9, ASCII or binary)
 *
 * A literal is 2 v for variable v, or 2 v + 1 for its negation; literal 0
 * is false and 1 true. Variables are defined by inputs, latches and AND
 * gates.
 */
struct Circuit {
    struct Input {
        unsigned literal;
        std::string name; ///< From the symbol table; empty if none.
        /// SYNTCOMP: inputs named "controllable_..." are the controller's, the others the environment's.
        bool controllable() const { return name.starts_with("controllable_"); }
    };
    struct Latch {
        unsigned literal;
        unsigned next;  ///< Literal of the next value.
        unsigned reset; ///< Initial value: 0, 1, or the latch's own literal (uninitialised).
    };
    struct And {
        unsigned lhs, rhs0, rhs1;
    };

    std::vector<Input> inputs;
    std::vector<Latch> latches;
    std::vector<unsigned> outputs; ///< Literals of the outputs, then of the bad-state properties (header field B).
    std::vector<And> ands;         ///< Ordered so that every gate comes after the gates it reads.
};

namespace detail {

// Cursor over AIGER input; counts lines for error messages.
struct AigerReader {
    std::string_view s;
    std::size_t line = 0;

    [[noreturn]] void fail(const std::string &msg) const {
        throw graphs::ParseError("AIGER parsing error, line " + std::to_string(line) + ": " + msg);
    }

    std::string_view next_line() {
        if (s.empty()) {
            ++line;
            fail("unexpected end of input");
        }
        const auto end = s.find('\n');
        auto result = s.substr(0, end);
        s.remove_prefix(end == std::string_view::npos ? s.size() : end + 1);
        ++line;
        if (result.ends_with('\r')) {
            result.remove_suffix(1);
        }
        return result;
    }

    /// The numbers on a line, separated by single spaces (one trailing space is tolerated); between @p min and @p max of them.
    std::vector<unsigned> numbers(std::string_view text, std::size_t min, std::size_t max) const {
        std::vector<unsigned> result;
        while (!text.empty()) {
            unsigned value = 0;
            const auto [end, error] = std::from_chars(text.data(), text.data() + text.size(), value);
            if (error != std::errc{} || (end != text.data() + text.size() && *end != ' ')) {
                fail("expected a number, got '" + std::string(text) + "'");
            }
            result.push_back(value);
            text.remove_prefix(end - text.data());
            if (!text.empty()) {
                text.remove_prefix(1);
            }
        }
        if (result.size() < min || result.size() > max) {
            fail("expected " + std::to_string(min) + (min == max ? "" : " to " + std::to_string(max)) + " numbers");
        }
        return result;
    }

    /// A number of the binary AND section: 7 bits per byte, least significant first, high bit set on all but the last.
    unsigned varint() {
        std::uint64_t value = 0;
        for (unsigned shift = 0;; shift += 7) {
            if (s.empty()) {
                fail("unexpected end of input in the binary AND gates");
            }
            const auto byte = static_cast<unsigned char>(s.front());
            s.remove_prefix(1);
            value |= std::uint64_t{byte & 0x7FU} << shift;
            if (value > 0xFFFFFFFFU || shift > 28) {
                fail("number too large in the binary AND gates");
            }
            if ((byte & 0x80U) == 0) {
                return static_cast<unsigned>(value);
            }
        }
    }
};

} // namespace detail

/**
 * @brief Read an AIGER file, ASCII ("aag") or binary ("aig"), chosen by its header
 *
 * Supports the header fields M I L O A B of AIGER 1.9 (B: bad-state
 * properties, read like outputs) and the latches' reset column; invariant
 * constraints, justice and fairness properties (C, J, F > 0) are rejected
 * with graphs::GraphValidationError. Reads the names of the inputs from
 * the symbol table, checks but ignores the other symbols, and ignores
 * everything from the first line that is not a symbol (normally "c", the
 * comment section) on. The AND gates are sorted
 * topologically, so they may come in any order in ASCII files.
 *
 * O(size of the input) expected time and space.
 *
 * @throws graphs::ParseError on malformed input: a bad header, a literal
 *         above 2M + 1, a variable defined twice or used but not defined, a
 *         cycle of AND gates.
 */
inline std::shared_ptr<Circuit> parse(std::istream &in) {
    const std::string text{std::istreambuf_iterator<char>(in), std::istreambuf_iterator<char>()};
    detail::AigerReader reader{text};
    const auto header = reader.next_line();
    const bool binary = header.starts_with("aig ");
    if (!binary && !header.starts_with("aag ")) {
        reader.fail("expected the header 'aag M I L O A' or 'aig M I L O A'");
    }
    auto fields = reader.numbers(header.substr(4), 5, 9);
    fields.resize(9, 0);
    const unsigned max_variable = fields[0], num_inputs = fields[1], num_latches = fields[2], num_ands = fields[4];
    const std::uint64_t num_outputs = std::uint64_t{fields[3]} + fields[5];
    if (fields[6] != 0 || fields[7] != 0 || fields[8] != 0) {
        throw graphs::GraphValidationError("AIGER: invariant constraints, justice and fairness properties are not supported");
    }
    const std::uint64_t defined = std::uint64_t{num_inputs} + num_latches + num_ands;
    if (max_variable > 0x7FFFFFFFU) {
        reader.fail("M is too large");
    }
    if (defined > max_variable || (binary && defined != max_variable)) {
        reader.fail(binary ? "binary AIGER needs M = I + L + A" : "M is less than I + L + A");
    }

    Circuit circuit;
    // Variable -> index of its AND gate, or -1 for an input or latch.
    std::unordered_map<unsigned, std::int64_t> definition;
    const auto check = [&](unsigned literal) {
        if (literal / 2 > max_variable) {
            reader.fail("literal " + std::to_string(literal) + " is above 2M + 1");
        }
        return literal;
    };
    const auto define = [&](unsigned literal, std::int64_t gate) {
        if (literal % 2 != 0 || literal == 0) {
            reader.fail("cannot define the literal " + std::to_string(literal));
        }
        if (!definition.emplace(check(literal) / 2, gate).second) {
            reader.fail("variable " + std::to_string(literal / 2) + " is defined twice");
        }
        return literal;
    };

    for (unsigned i = 0; i < num_inputs; ++i) {
        const unsigned literal = binary ? 2 * (i + 1) : reader.numbers(reader.next_line(), 1, 1)[0];
        circuit.inputs.push_back({define(literal, -1), {}});
    }
    for (unsigned l = 0; l < num_latches; ++l) {
        const auto values = reader.numbers(reader.next_line(), binary ? 1 : 2, binary ? 2 : 3);
        const unsigned literal = binary ? 2 * (num_inputs + l + 1) : values[0];
        const unsigned next = values[binary ? 0 : 1];
        const unsigned reset = values.size() == (binary ? 2U : 3U) ? values.back() : 0;
        if (reset > 1 && reset != literal) {
            reader.fail("a latch's reset value must be 0, 1 or its own literal");
        }
        circuit.latches.push_back({define(literal, -1), check(next), reset});
    }
    for (std::uint64_t o = 0; o < num_outputs; ++o) {
        circuit.outputs.push_back(check(reader.numbers(reader.next_line(), 1, 1)[0]));
    }
    for (unsigned a = 0; a < num_ands; ++a) {
        Circuit::And gate{};
        if (binary) {
            gate.lhs = 2 * (num_inputs + num_latches + a + 1);
            const unsigned delta0 = reader.varint();
            const unsigned delta1 = reader.varint();
            if (delta0 == 0 || delta0 > gate.lhs || delta1 > gate.lhs - delta0) {
                reader.fail("invalid delta in binary AND gate " + std::to_string(a));
            }
            gate.rhs0 = gate.lhs - delta0;
            gate.rhs1 = gate.rhs0 - delta1;
        } else {
            const auto values = reader.numbers(reader.next_line(), 3, 3);
            gate = {values[0], check(values[1]), check(values[2])};
        }
        define(gate.lhs, a);
        circuit.ands.push_back(gate);
    }

    // Symbol table, up to the comment section ("c") or, as in some SYNTCOMP files, the first line that is not a symbol.
    while (!reader.s.empty()) {
        const auto line = reader.next_line();
        const auto space = line.find(' ');
        if (line.size() < 2 || std::string_view("ilob").find(line[0]) == std::string_view::npos ||
            std::isdigit(static_cast<unsigned char>(line[1])) == 0 || space == std::string_view::npos) {
            break;
        }
        const unsigned position = reader.numbers(line.substr(1, space - 1), 1, 1)[0];
        const std::uint64_t count = line[0] == 'i' ? num_inputs : line[0] == 'l' ? num_latches
                                                              : line[0] == 'o'   ? fields[3]
                                                                                 : fields[5];
        if (position >= count) {
            reader.fail("symbol for a non-existent " + std::string(line.substr(0, space)));
        }
        if (line[0] == 'i') {
            circuit.inputs[position].name = line.substr(space + 1);
        }
    }

    // Every literal read must be defined; sort the gates so that each comes after the gates it reads (DFS post-order).
    const auto gate_of = [&](unsigned literal) -> std::int64_t {
        if (literal < 2) {
            return -1;
        }
        const auto it = definition.find(literal / 2);
        if (it == definition.end()) {
            throw graphs::ParseError("AIGER: variable " + std::to_string(literal / 2) + " is used but not defined");
        }
        return it->second;
    };
    for (const auto &latch : circuit.latches) {
        gate_of(latch.next);
    }
    for (const unsigned output : circuit.outputs) {
        gate_of(output);
    }
    std::vector<Circuit::And> sorted;
    sorted.reserve(num_ands);
    std::vector<std::uint8_t> state(num_ands, 0);   // 0 unvisited, 1 on the stack, 2 done
    std::vector<std::pair<std::size_t, int>> stack; // gate, number of inputs visited
    for (std::size_t root = 0; root < num_ands; ++root) {
        if (state[root] == 0) {
            stack.emplace_back(root, 0);
            state[root] = 1;
        }
        while (!stack.empty()) {
            auto &[gate, visited] = stack.back();
            if (visited == 2) {
                state[gate] = 2;
                sorted.push_back(circuit.ands[gate]);
                stack.pop_back();
                continue;
            }
            const auto child = gate_of(visited++ == 0 ? circuit.ands[gate].rhs0 : circuit.ands[gate].rhs1);
            if (child >= 0 && state[child] == 1) {
                throw graphs::ParseError("AIGER: the AND gates have a cycle through variable " +
                                         std::to_string(circuit.ands[child].lhs / 2));
            }
            if (child >= 0 && state[child] == 0) {
                state[child] = 1;
                stack.emplace_back(child, 0);
            }
        }
    }
    circuit.ands = std::move(sorted);
    return std::make_shared<Circuit>(std::move(circuit));
}

/** @brief Open @p filename and forward to parse(std::istream&). */
inline std::shared_ptr<Circuit> parse(const std::string &filename) {
    std::ifstream file(filename, std::ios::binary);
    if (!file.is_open()) {
        throw std::ios_base::failure("Failed to open file: " + filename);
    }
    return parse(file);
}

/**
 * @brief Check that a circuit is a SYNTCOMP safety game: it has exactly one output (or bad-state property), which
 *        marks the bad states, and every latch is initialised to 0 or 1
 * @throws graphs::GraphValidationError otherwise. O(L).
 */
struct SafetyGameValidator {
    static void validate(const Circuit &circuit) {
        if (circuit.outputs.size() != 1) {
            throw graphs::GraphValidationError("AIGER safety game: expected exactly one output (bad), got " +
                                               std::to_string(circuit.outputs.size()));
        }
        for (const auto &latch : circuit.latches) {
            if (latch.reset > 1) {
                throw graphs::GraphValidationError("AIGER safety game: latch " + std::to_string(latch.literal) +
                                                   " is uninitialised");
            }
        }
    }
};

} // namespace aiger
} // namespace parity
} // namespace ggg
