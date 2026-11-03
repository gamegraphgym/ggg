#include "libggg/parity/aiger.hpp"
#include "libggg/parity/input.hpp"
#include <boost/test/unit_test.hpp>
#include <sstream>
#include <string>
#include <variant>
#include <vector>

using ggg::parity::aiger::Circuit;

namespace {

Circuit parse(const std::string &text) {
    std::istringstream in(text);
    return *ggg::parity::aiger::parse(in);
}

void check_equal(const Circuit &a, const Circuit &b) {
    BOOST_REQUIRE_EQUAL(a.inputs.size(), b.inputs.size());
    for (std::size_t i = 0; i < a.inputs.size(); ++i) {
        BOOST_CHECK_EQUAL(a.inputs[i].literal, b.inputs[i].literal);
        BOOST_CHECK_EQUAL(a.inputs[i].name, b.inputs[i].name);
    }
    BOOST_REQUIRE_EQUAL(a.latches.size(), b.latches.size());
    for (std::size_t l = 0; l < a.latches.size(); ++l) {
        BOOST_CHECK_EQUAL(a.latches[l].literal, b.latches[l].literal);
        BOOST_CHECK_EQUAL(a.latches[l].next, b.latches[l].next);
        BOOST_CHECK_EQUAL(a.latches[l].reset, b.latches[l].reset);
    }
    BOOST_CHECK(a.outputs == b.outputs);
    BOOST_REQUIRE_EQUAL(a.ands.size(), b.ands.size());
    for (std::size_t g = 0; g < a.ands.size(); ++g) {
        BOOST_CHECK_EQUAL(a.ands[g].lhs, b.ands[g].lhs);
        BOOST_CHECK_EQUAL(a.ands[g].rhs0, b.ands[g].rhs0);
        BOOST_CHECK_EQUAL(a.ands[g].rhs1, b.ands[g].rhs1);
    }
}

// x' = u & !c, bad = x: the controller wins with c = u.
const std::string ASCII_GAME = "aag 4 2 1 1 1\n2\n4\n6 8\n6\n8 5 2\n"
                               "i0 u\ni1 controllable_c\nl0 x\no0 bad\nc\nany comment\n";
// The same in binary: input and latch literals implicit, AND gate 8 = 5 & 2 as the deltas 8 - 5 = 3 and 5 - 2 = 3.
const std::string BINARY_GAME = "aig 4 2 1 1 1\n8\n6\n\x03\x03"
                                "i0 u\ni1 controllable_c\nl0 x\no0 bad\nc\nany comment\n";

} // namespace

BOOST_AUTO_TEST_SUITE(AigerParserTests)

BOOST_AUTO_TEST_CASE(AsciiGame) {
    const auto c = parse(ASCII_GAME);
    BOOST_REQUIRE_EQUAL(c.inputs.size(), 2U);
    BOOST_CHECK_EQUAL(c.inputs[0].literal, 2U);
    BOOST_CHECK(!c.inputs[0].controllable());
    BOOST_CHECK(c.inputs[1].controllable());
    BOOST_REQUIRE_EQUAL(c.latches.size(), 1U);
    BOOST_CHECK_EQUAL(c.latches[0].literal, 6U);
    BOOST_CHECK_EQUAL(c.latches[0].next, 8U);
    BOOST_CHECK_EQUAL(c.latches[0].reset, 0U);
    BOOST_CHECK(c.outputs == std::vector<unsigned>{6});
    BOOST_REQUIRE_EQUAL(c.ands.size(), 1U);
    BOOST_CHECK_EQUAL(c.ands[0].rhs0, 5U);
    BOOST_CHECK_EQUAL(c.ands[0].rhs1, 2U);
    BOOST_CHECK_NO_THROW(ggg::parity::aiger::SafetyGameValidator::validate(c));
}

BOOST_AUTO_TEST_CASE(BinaryEqualsAscii) {
    check_equal(parse(BINARY_GAME), parse(ASCII_GAME));
}

BOOST_AUTO_TEST_CASE(BinaryMultiByteDeltas) {
    // 100 inputs; gate 202 = 200 & 2: deltas 2 and 198 = 0xC6 0x01 (7 bits per byte, least significant first).
    std::string ascii = "aag 101 100 0 1 1\n";
    for (unsigned i = 1; i <= 100; ++i) {
        ascii += std::to_string(2 * i) + "\n";
    }
    ascii += "202\n202 200 2\n";
    check_equal(parse(std::string("aig 101 100 0 1 1\n202\n\x02\xC6\x01", 25)), parse(ascii));
}

BOOST_AUTO_TEST_CASE(Aiger19HeaderAndReset) {
    // A bad-state property (B = 1) instead of an output; a latch reset to 1, and one uninitialised.
    auto c = parse("aag 2 0 2 0 0 1\n2 3 1\n4 4 4\n2\n");
    BOOST_CHECK(c.outputs == std::vector<unsigned>{2});
    BOOST_CHECK_EQUAL(c.latches[0].reset, 1U);
    BOOST_CHECK_EQUAL(c.latches[1].reset, 4U);
    BOOST_CHECK_THROW(ggg::parity::aiger::SafetyGameValidator::validate(c), ggg::graphs::GraphValidationError);
    c.latches.pop_back();
    BOOST_CHECK_NO_THROW(ggg::parity::aiger::SafetyGameValidator::validate(c));
    // Binary latch line with a reset value; CRLF line ends.
    check_equal(parse("aig 1 0 1 0 0 1\r\n3 1\r\n2\r\n"), parse("aag 1 0 1 0 0 1\n2 3 1\n2\n"));
}

BOOST_AUTO_TEST_CASE(CommentsWithoutC) {
    // Some SYNTCOMP files start their comments right after the symbol table, without the line "c".
    const auto c = parse("aag 1 1 0 1 0\n2\n2\ni0 controllable_x\n#!SYNTCOMP\nSTATUS : realizable\ni5 y\n");
    BOOST_CHECK_EQUAL(c.inputs[0].name, "controllable_x");
}

BOOST_AUTO_TEST_CASE(AndGatesSortedTopologically) {
    const auto c = parse("aag 3 1 0 1 2\n2\n6\n6 4 2\n4 3 2\n");
    BOOST_REQUIRE_EQUAL(c.ands.size(), 2U);
    BOOST_CHECK_EQUAL(c.ands[0].lhs, 4U);
    BOOST_CHECK_EQUAL(c.ands[1].lhs, 6U);
}

BOOST_AUTO_TEST_CASE(NotASafetyGame) {
    using ggg::graphs::GraphValidationError;
    using ggg::parity::aiger::SafetyGameValidator;
    BOOST_CHECK_THROW(SafetyGameValidator::validate(parse("aag 1 1 0 2 0\n2\n2\n3\n")), GraphValidationError);
    BOOST_CHECK_THROW(SafetyGameValidator::validate(parse("aag 1 1 0 0 0\n2\n")), GraphValidationError);
    BOOST_CHECK_THROW(parse("aag 1 1 0 1 0 0 1\n2\n2\n3\n"), GraphValidationError); // invariant constraint
}

BOOST_AUTO_TEST_CASE(MalformedInput) {
    using ggg::graphs::ParseError;
    BOOST_CHECK_THROW(parse(""), ParseError);
    BOOST_CHECK_THROW(parse("aig\n"), ParseError);
    BOOST_CHECK_THROW(parse("aag 1 1 0 1\n2\n2\n"), ParseError);                         // header too short
    BOOST_CHECK_THROW(parse("aag 1 1 0 1 0\n2\n4\n"), ParseError);                       // literal above 2M + 1
    BOOST_CHECK_THROW(parse("aag 2 2 0 1 0\n2\n2\n2\n"), ParseError);                    // defined twice
    BOOST_CHECK_THROW(parse("aag 1 1 0 1 0\n3\n2\n"), ParseError);                       // odd input literal
    BOOST_CHECK_THROW(parse("aag 2 1 0 1 0\n2\n4\n"), ParseError);                       // used, not defined
    BOOST_CHECK_THROW(parse("aag 3 1 0 1 2\n2\n4\n4 6 2\n6 4 2\n"), ParseError);         // cycle
    BOOST_CHECK_THROW(parse("aag 1 1 0 0 1\n2\n4 2 2\n"), ParseError);                   // M < I + L + A
    BOOST_CHECK_THROW(parse(std::string("aig 2 1 0 1 1\n4\n\x05\x00", 18)), ParseError); // delta above lhs
    BOOST_CHECK_THROW(parse("aig 2 1 0 1 1\n4\n\x82"), ParseError);                      // truncated
    BOOST_CHECK_THROW(parse("aag 1 0 1 0 0\n2 3 3\n"), ParseError);                      // bad reset value
    BOOST_CHECK_THROW(parse("aag 1 1 0 1 0\n2\n2\ni1 x\n"), ParseError);                 // symbol of a missing input
    try {
        parse("aag 1 1 0 1 0\n2\nq\n");
        BOOST_FAIL("expected ParseError");
    } catch (const ParseError &e) {
        BOOST_CHECK(std::string(e.what()).find("line 3") != std::string::npos);
    }
}

BOOST_AUTO_TEST_CASE(ParseInputDetectsAiger) {
    const auto input = [](const std::string &text) {
        std::istringstream in(text);
        return ggg::parity::parse_input(in);
    };
    BOOST_CHECK(std::holds_alternative<Circuit>(*input("aag 1 1 0 1 0\n2\n2\n")));
    BOOST_CHECK(std::holds_alternative<Circuit>(*input("aig 1 1 0 1 0\n2\n")));
    BOOST_CHECK(std::holds_alternative<ggg::parity::graph::Graph>(*input("parity 0;\n0 0 0 0;\n")));
    BOOST_CHECK(std::holds_alternative<ggg::parity::graph::Graph>(*input("digraph { a [player=0, priority=0]; a -> a; }")));
}

BOOST_AUTO_TEST_SUITE_END()
