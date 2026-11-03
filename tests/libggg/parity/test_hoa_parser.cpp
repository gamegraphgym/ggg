#include "libggg/parity/hoa.hpp"
#include "libggg/parity/input.hpp"
#include <boost/test/unit_test.hpp>
#include <sstream>
#include <string>
#include <variant>
#include <vector>

using ggg::graphs::GraphValidationError;
using ggg::graphs::ParseError;
using ggg::parity::hoa::Automaton;
using Op = ggg::parity::hoa::Automaton::Node::Op;

namespace {

Automaton parse(const std::string &text) {
    std::istringstream in(text);
    return *ggg::parity::hoa::parse(in);
}

void validate(const std::string &text) { ggg::parity::hoa::GameValidator::validate(parse(text)); }

// The controller must copy the environment's AP 0 into AP 1, or the run sees the odd set 1 forever.
const std::string HEADER = "HOA: v1\nStates: 2\nStart: 0\nAP: 2 \"r\" \"g\"\ncontrollable-AP: 1\n"
                           "acc-name: parity max even 3\nAcceptance: 3 Inf(2) | (Fin(1) & Inf(0))\n";
const std::string COPY = HEADER + "--BODY--\n"
                                  "State: 0 \"ok\" /* comment /* nested */ */\n"
                                  "[(0 & 1) | (!0&!1)] 0 {0}\n[0 & !1 | !0 & 1] 1 {1}\n"
                                  "State: 1\n[t] 1 { 1 2 }\n--END--\n";

} // namespace

BOOST_AUTO_TEST_SUITE(HoaParserTests)

BOOST_AUTO_TEST_CASE(ParsesHeaderAndBody) {
    const auto automaton = parse(COPY);
    BOOST_CHECK_EQUAL(automaton.num_aps, 2U);
    BOOST_CHECK((automaton.controllable == std::vector<bool>{false, true}));
    BOOST_CHECK((automaton.start == std::vector<unsigned>{0}));
    BOOST_CHECK_EQUAL(automaton.num_sets, 3U);
    BOOST_CHECK_EQUAL(automaton.acceptance, "Inf(2)|(Fin(1)&Inf(0))");
    BOOST_REQUIRE_EQUAL(automaton.states.size(), 2U);
    BOOST_REQUIRE_EQUAL(automaton.states[0].edges.size(), 2U);
    BOOST_CHECK_EQUAL(automaton.states[0].edges[1].target, 1U);
    BOOST_CHECK((automaton.states[0].edges[1].marks == std::vector<unsigned>{1}));
    BOOST_CHECK((automaton.states[1].edges[0].marks == std::vector<unsigned>{1, 2}));
    // & binds tighter than |: the second label is (0 & !1) | (!0 & 1).
    const auto &root = automaton.nodes[automaton.states[0].edges[1].label];
    BOOST_CHECK(root.op == Op::Or);
    BOOST_CHECK(automaton.nodes[root.left].op == Op::And && automaton.nodes[root.right].op == Op::And);
    BOOST_CHECK(automaton.nodes[automaton.states[1].edges[0].label].op == Op::True);
    BOOST_CHECK_NO_THROW(ggg::parity::hoa::GameValidator::validate(automaton));
}

BOOST_AUTO_TEST_CASE(ParsesStateLabelsMarksAndAliases) {
    const auto automaton =
        parse("HOA: v1\nStates: 1\nStart: 0\nAP: 1 \"a\"\nAlias: @x !0\nAlias: @y @x | 0\nAcceptance: 1 Inf(0)\n"
              "tool: \"x\" \"1.0\"\nproperties: deterministic\n--BODY--\nState: [@y] 0 {0}\n0\n--END--\n");
    BOOST_CHECK((automaton.controllable == std::vector<bool>{false}));
    BOOST_CHECK((automaton.states[0].marks == std::vector<unsigned>{0}));
    BOOST_CHECK(automaton.nodes[automaton.states[0].label].op == Op::Or);
    BOOST_CHECK_EQUAL(automaton.states[0].edges[0].label, Automaton::NoLabel);
    BOOST_CHECK_NO_THROW(ggg::parity::hoa::GameValidator::validate(automaton));
}

BOOST_AUTO_TEST_CASE(RejectsMalformedInput) {
    const auto body = "--BODY--\nState: 0\n[t] 0 {0}\nState: 1\n[t] 1 {0}\n--END--\n";
    for (const std::string &text : std::vector<std::string>{
             std::string("HOA: v2\n"),                                                   // version
             std::string("States: 1\n"),                                                 // no HOA:
             "HOA: v1\nStates: 2\nStart: 0\nAcceptance: 3 Inf(2)\n" + std::string(body), // no AP:
             HEADER + "--BODY--\nState: 0\n[2] 0 {0}\n--END--\n",                        // AP 2 not declared
             HEADER + "--BODY--\nState: 0\n[@a] 0 {0}\n--END--\n",                       // undefined alias
             HEADER + "--BODY--\nState: 0\n[0 & ] 0\n--END--\n",                         // bad label
             HEADER + "--BODY--\nState: 0\n[t] 2\n--END--\n",                            // target beyond States
             HEADER + "--BODY--\nState: 0\n[t] 0\nState: 0\n--END--\n",                  // state twice
             HEADER + "--BODY--\nState: 0\n[t] 0 {0\n--END--\n",                         // unclosed marks
             HEADER + "--BODY--\nState: 0\n[t] 0\n",                                     // no --END--
             HEADER + "/* open\n--BODY--\n",                                             // unterminated comment
             "HOA: v1\nStates: 1\nAP: 1 \"a\"\ncontrollable-AP: 1\nAcceptance: 1 Inf(0)\n--BODY--\n--END--\n",
         }) {
        BOOST_CHECK_THROW(parse(text), ParseError);
    }
}

BOOST_AUTO_TEST_CASE(RejectsUnsupportedGames) {
    const auto edges = "--BODY--\nState: 0\n[t] 0 {0}\nState: 1\n[t] 1 {0}\n--END--\n";
    // Universal branching is rejected by the parser, the rest by the validator.
    BOOST_CHECK_THROW(parse(HEADER + "--BODY--\nState: 0\n[t] 0&1\n--END--\n"), GraphValidationError);
    BOOST_CHECK_THROW(parse("HOA: v1\nStates: 2\nStart: 0&1\nAP: 0\nAcceptance: 1 Inf(0)\n" + std::string(edges)),
                      GraphValidationError);
    for (const std::string &text : std::vector<std::string>{
             "HOA: v1\nStates: 2\nAP: 0\nAcceptance: 1 Inf(0)\n" + std::string(edges),                     // no Start
             "HOA: v1\nStates: 2\nStart: 0\nStart: 1\nAP: 0\nAcceptance: 1 Inf(0)\n" + std::string(edges), // two
             "HOA: v1\nStates: 2\nStart: 0\nAP: 0\nAcceptance: 2 Inf(0) & Inf(1)\n" + std::string(edges),  // gen. Büchi
             "HOA: v1\nStates: 2\nStart: 0\nAP: 0\nAcceptance: 1 Inf(1)\n" + std::string(edges),           // set 1 of 1
             "HOA: v1\nStates: 2\nStart: 0\nAP: 0\nAcceptance: 1 Inf(0)\n--BODY--\nState: 0 {1}\n[t] 0\n--END--\n",
             HEADER + "--BODY--\nState: 0\n0\n--END--\n",         // implicit label
             HEADER + "--BODY--\nState: [t] 0\n[t] 0\n--END--\n", // state and edge label
         }) {
        BOOST_CHECK_THROW(validate(text), GraphValidationError);
    }
}

// The four canonical parity formulas and their normalisation to max-even priorities.
BOOST_AUTO_TEST_CASE(ParityConditionsAndPriorities) {
    const auto condition = [](unsigned k, const std::string &formula) {
        Automaton automaton;
        automaton.num_sets = k;
        automaton.acceptance = formula;
        return ggg::parity::hoa::parity_condition(automaton);
    };
    const auto max_even = condition(3, "Inf(2)|(Fin(1)&Inf(0))");
    const auto max_odd = condition(3, "Fin(2)&(Inf(1)|Fin(0))");
    const auto min_even = condition(3, "Inf(0)|(Fin(1)&Inf(2))");
    const auto min_odd = condition(4, "Fin(0)&(Inf(1)|(Fin(2)&Inf(3)))");
    BOOST_REQUIRE(max_even && max_odd && min_even && min_odd);
    BOOST_CHECK(max_even->max && max_even->even && max_odd->max && !max_odd->even);
    BOOST_CHECK(!min_even->max && min_even->even && !min_odd->max && !min_odd->even);
    BOOST_CHECK(condition(1, "Inf(0)") && condition(2, "Fin(0)&Inf(1)") && condition(0, "f"));
    BOOST_CHECK(!condition(2, "Inf(0)&Inf(1)") && !condition(3, "Inf(2)|Fin(1)&Inf(0)") && !condition(5, "Inf(0)"));

    using ggg::parity::hoa::priority;
    // Max even 3: no mark < 0 < 1 < 2, and even exactly for the good sets 0 and 2.
    BOOST_CHECK((std::vector<int>{priority(*max_even, 3, {}), priority(*max_even, 3, {0}), priority(*max_even, 3, {1}),
                                  priority(*max_even, 3, {2}), priority(*max_even, 3, {0, 2})} ==
                 std::vector<int>{1, 2, 3, 4, 4}));
    // Max odd 3: no mark (good: HOA's innermost Fin(0) accepts the empty set) < 0 < 1 < 2.
    BOOST_CHECK((std::vector<int>{priority(*max_odd, 3, {}), priority(*max_odd, 3, {0}), priority(*max_odd, 3, {2})} ==
                 std::vector<int>{0, 1, 3}));
    // Min even 3: 2 < 1 < 0, no mark least (it counts as set 3, odd).
    BOOST_CHECK((std::vector<int>{priority(*min_even, 3, {}), priority(*min_even, 3, {2}), priority(*min_even, 3, {0}),
                                  priority(*min_even, 3, {0, 1})} == std::vector<int>{1, 2, 4, 4}));
    // Min odd 4: no mark counts as set 4, even, so bad.
    BOOST_CHECK((std::vector<int>{priority(*min_odd, 4, {}), priority(*min_odd, 4, {3}), priority(*min_odd, 4, {0})} ==
                 std::vector<int>{1, 2, 5}));
}

BOOST_AUTO_TEST_CASE(ParseInputDetectsHoa) {
    std::istringstream in("/* leading comment */\n" + COPY);
    BOOST_CHECK(std::holds_alternative<Automaton>(*ggg::parity::parse_input(in)));
}

BOOST_AUTO_TEST_SUITE_END()
