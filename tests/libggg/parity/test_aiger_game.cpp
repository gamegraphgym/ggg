#include "libggg/arena/sylvan_test_session.hpp"
#include "libggg/parity/aiger.hpp"
#include "libggg/parity/aiger_game.hpp"
#include "libggg/parity/solvers/recursive_arena.hpp"
#include <boost/test/unit_test.hpp>
#include <algorithm>
#include <random>
#include <set>
#include <sstream>
#include <string>
#include <vector>

using ggg::arena::Vertex;
using ggg::parity::aiger::Circuit;

namespace {

Circuit parse(const std::string &text) {
    std::istringstream in(text);
    return *ggg::parity::aiger::parse(in);
}

// Initial winner on the round arena: 0 if the circuit is realizable.
int symbolic_winner(const Circuit &circuit) {
    int winner = -1;
    ggg::test::session().run([&] { winner = ggg::arena::initial_winner(ggg::parity::aiger::make_game(circuit)); });
    return winner;
}

// The same game built explicitly by simulating the circuit on every state and input, solved on the explicit arena.
// Vertices: environment vertices x, controller vertices (x, u), the sink.
int explicit_winner(const Circuit &circuit) {
    std::vector<unsigned> uncontrollable, controllable;
    for (const auto &input : circuit.inputs) {
        (input.controllable() ? controllable : uncontrollable).push_back(input.literal);
    }
    const std::size_t num_latches = circuit.latches.size();
    const std::size_t states = std::size_t{1} << num_latches;
    const std::size_t choices = std::size_t{1} << uncontrollable.size();
    const auto sink = static_cast<Vertex>(states + (states * choices));
    std::vector<int> owners(sink + 1, 1);
    std::vector<std::size_t> offsets{0};
    std::vector<Vertex> succ;
    for (std::size_t x = 0; x < states; ++x) {
        for (std::size_t u = 0; u < choices; ++u) {
            succ.push_back(static_cast<Vertex>(states + (x * choices) + u));
        }
        offsets.push_back(succ.size());
    }
    unsigned max_variable = 0;
    for (const auto &input : circuit.inputs) {
        max_variable = std::max(max_variable, input.literal / 2);
    }
    for (const auto &latch : circuit.latches) {
        max_variable = std::max(max_variable, latch.literal / 2);
    }
    for (const auto &gate : circuit.ands) {
        max_variable = std::max(max_variable, gate.lhs / 2);
    }
    std::vector<bool> value(max_variable + 1);
    const auto literal = [&value](unsigned lit) { return value[lit / 2] != (lit % 2 == 1); };
    for (std::size_t x = 0; x < states; ++x) {
        for (std::size_t u = 0; u < choices; ++u) {
            owners[states + (x * choices) + u] = 0;
            std::set<Vertex> targets;
            for (std::size_t c = 0; c < (std::size_t{1} << controllable.size()); ++c) {
                for (std::size_t l = 0; l < num_latches; ++l) {
                    value[circuit.latches[l].literal / 2] = ((x >> l) & 1U) != 0;
                }
                for (std::size_t i = 0; i < uncontrollable.size(); ++i) {
                    value[uncontrollable[i] / 2] = ((u >> i) & 1U) != 0;
                }
                for (std::size_t i = 0; i < controllable.size(); ++i) {
                    value[controllable[i] / 2] = ((c >> i) & 1U) != 0;
                }
                for (const auto &gate : circuit.ands) {
                    value[gate.lhs / 2] = literal(gate.rhs0) && literal(gate.rhs1);
                }
                Vertex next = 0;
                for (std::size_t l = 0; l < num_latches; ++l) {
                    next |= (literal(circuit.latches[l].next) ? 1U : 0U) << l;
                }
                targets.insert(literal(circuit.outputs[0]) ? sink : next);
            }
            succ.insert(succ.end(), targets.begin(), targets.end());
            offsets.push_back(succ.size());
        }
    }
    succ.push_back(sink);
    offsets.push_back(succ.size());
    const ggg::arena::ExplicitArena game(std::move(owners), std::move(offsets), std::move(succ));
    std::vector<int> priorities(game.num_vertices(), 0);
    priorities[sink] = 1;
    auto strategy = game.empty_edges();
    const auto won = ggg::parity::zielonka(game, priorities, game.full_set(), strategy);
    Vertex initial = 0;
    for (std::size_t l = 0; l < num_latches; ++l) {
        initial |= circuit.latches[l].reset << l;
    }
    return won[0].contains(initial) ? 0 : 1;
}

void write_varint(std::string &out, unsigned x) {
    while (x >= 0x80) {
        out += static_cast<char>((x & 0x7FU) | 0x80U);
        x >>= 7;
    }
    out += static_cast<char>(x);
}

// A random circuit with at most 3 + 3 inputs, 4 latches and 8 AND gates, in ASCII and in binary AIGER.
std::pair<std::string, std::string> random_aiger(std::mt19937 &gen) {
    const unsigned num_controllable = gen() % 4, num_inputs = num_controllable + (gen() % 4);
    const unsigned num_latches = gen() % 5, num_ands = gen() % 9;
    const unsigned max_variable = num_inputs + num_latches + num_ands;
    std::vector<bool> controllable(num_inputs, false);
    std::fill_n(controllable.begin(), num_controllable, true);
    std::shuffle(controllable.begin(), controllable.end(), gen);
    const auto literal_below = [&gen](unsigned variable) { return (2 * static_cast<unsigned>(gen() % variable)) + (gen() % 2); };

    const std::string header = std::to_string(max_variable) + " " + std::to_string(num_inputs) + " " +
                               std::to_string(num_latches) + " 1 " + std::to_string(num_ands) + "\n";
    std::string ascii = "aag " + header, binary = "aig " + header;
    for (unsigned i = 0; i < num_inputs; ++i) {
        ascii += std::to_string(2 * (i + 1)) + "\n";
    }
    for (unsigned l = 0; l < num_latches; ++l) {
        const auto line = std::to_string(literal_below(max_variable + 1)) + " " + std::to_string(gen() % 2) + "\n";
        ascii += std::to_string(2 * (num_inputs + l + 1)) + " " + line;
        binary += line;
    }
    const auto bad = std::to_string(literal_below(max_variable + 1)) + "\n";
    ascii += bad;
    binary += bad;
    for (unsigned a = 0; a < num_ands; ++a) {
        const unsigned lhs = 2 * (num_inputs + num_latches + a + 1);
        const unsigned x = literal_below(lhs / 2), y = literal_below(lhs / 2);
        const unsigned rhs0 = std::max(x, y), rhs1 = std::min(x, y);
        ascii += std::to_string(lhs) + " " + std::to_string(rhs0) + " " + std::to_string(rhs1) + "\n";
        write_varint(binary, lhs - rhs0);
        write_varint(binary, rhs0 - rhs1);
    }
    std::string symbols;
    for (unsigned i = 0; i < num_inputs; ++i) {
        symbols += "i" + std::to_string(i) + (controllable[i] ? " controllable_" : " ") + "in" + std::to_string(i) + "\n";
    }
    return {ascii + symbols, binary + symbols};
}

} // namespace

BOOST_AUTO_TEST_SUITE(AigerGameTests)

BOOST_AUTO_TEST_CASE(SmallGames) {
    // x' = u & !c, bad = x: the controller keeps x at 0 with c = u.
    const auto realizable = parse("aag 4 2 1 1 1\n2\n4\n6 8\n6\n8 5 2\ni0 u\ni1 controllable_c\n");
    BOOST_CHECK_EQUAL(symbolic_winner(realizable), 0);
    BOOST_CHECK_EQUAL(explicit_winner(realizable), 0);
    // x' = u, bad = x: the environment sets u.
    const auto unrealizable = parse("aag 3 2 1 1 0\n2\n4\n6 2\n6\ni0 u\ni1 controllable_c\n");
    BOOST_CHECK_EQUAL(symbolic_winner(unrealizable), 1);
    // bad = x, latch reset to 1: lost at once; reset to 0 and never set: won.
    BOOST_CHECK_EQUAL(symbolic_winner(parse("aag 1 0 1 1 0\n2 2 1\n2\n")), 1);
    BOOST_CHECK_EQUAL(symbolic_winner(parse("aag 1 0 1 1 0\n2 2 0\n2\n")), 0);
    // bad = c | u (as !(!c & !u)): lost if u is the environment's, won if both inputs are the controller's.
    BOOST_CHECK_EQUAL(symbolic_winner(parse("aag 3 2 0 1 1\n2\n4\n7\n6 5 3\ni0 controllable_c\n")), 1);
    BOOST_CHECK_EQUAL(symbolic_winner(parse("aag 3 2 0 1 1\n2\n4\n7\n6 5 3\ni0 controllable_c\ni1 controllable_d\n")), 0);
    // bad = u xor c: won by c = u, as the controller picks c after seeing u (lost if the order were reversed).
    const auto xor_game = "aag 5 2 0 1 3\n2\n4\n11\n6 5 2\n8 4 3\n10 9 7\ni1 controllable_c\n";
    BOOST_CHECK_EQUAL(symbolic_winner(parse(xor_game)), 0);
    BOOST_CHECK_EQUAL(explicit_winner(parse(xor_game)), 0);
}

// The round arena agrees with the explicit game on random circuits, read from ASCII and from binary AIGER, from
// their reset state and from every other initial state.
BOOST_AUTO_TEST_CASE(MatchesExplicitGame) {
    std::mt19937 gen(11);
    int realizable = 0, states = 0;
    constexpr int rounds = 300;
    for (int round = 0; round < rounds; ++round) {
        const auto [ascii, binary] = random_aiger(gen);
        auto circuit = parse(ascii);
        const int expected = explicit_winner(circuit);
        BOOST_CHECK_MESSAGE(symbolic_winner(parse(binary)) == expected, "binary of:\n"
                                                                            << ascii);
        realizable += expected == 0 ? 1 : 0;
        for (unsigned x = 0; x < (1U << circuit.latches.size()); ++x, ++states) {
            for (std::size_t l = 0; l < circuit.latches.size(); ++l) {
                circuit.latches[l].reset = (x >> l) & 1U;
            }
            BOOST_CHECK_MESSAGE(symbolic_winner(circuit) == explicit_winner(circuit), "state " << x << " of:\n"
                                                                                               << ascii);
        }
    }
    BOOST_TEST_MESSAGE(realizable << " of " << rounds << " random circuits realizable; " << states << " states checked");
    BOOST_CHECK(realizable > rounds / 5 && realizable < rounds * 4 / 5);
}

BOOST_AUTO_TEST_SUITE_END()
