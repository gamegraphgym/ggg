#include "libggg/arena/sylvan_test_session.hpp"
#include "libggg/parity/hoa_game.hpp"
#include <boost/test/unit_test.hpp>
#include <sstream>
#include <string>

using ggg::graphs::GraphValidationError;

namespace {

// Initial winner of the HOA game on BDDs: 0 if the controller wins.
int winner(const std::string &text) {
    std::istringstream in(text);
    const auto automaton = ggg::parity::hoa::parse(in);
    ggg::parity::hoa::GameValidator::validate(*automaton);
    int result = -1;
    ggg::test::session().run([&] { result = ggg::arena::initial_winner(ggg::parity::hoa::make_game(*automaton)); });
    return result;
}

// AP 0 and AP 1, of which @p controllable is the controller's; Büchi: set 0 infinitely often.
std::string copy_game(int controllable) {
    return "HOA: v1\nStates: 2\nStart: 0\nAP: 2 \"a\" \"b\"\ncontrollable-AP: " + std::to_string(controllable) +
           "\nAcceptance: 1 Inf(0)\n--BODY--\n"
           "State: 0\n[0 & 1 | !0 & !1] 0 {0}\n[0 & !1 | !0 & 1] 1\nState: 1\n[t] 1\n--END--\n";
}

} // namespace

BOOST_AUTO_TEST_SUITE(HoaGameTests)

// The environment moves first: the controller sees its letter and copies it (were the controller first, the
// environment would always differ).
BOOST_AUTO_TEST_CASE(EnvironmentMovesFirst) {
    BOOST_CHECK_EQUAL(winner(copy_game(1)), 0);
    BOOST_CHECK_EQUAL(winner(copy_game(0)), 0);
}

// Transition-based priorities: the play must take the edge marked with the good set infinitely often.
BOOST_AUTO_TEST_CASE(TransitionPriorities) {
    // Max odd 2: set 1 is good. The controller chooses between a loop marked 0 and one marked 1.
    const auto choose = [](const std::string &acceptance) {
        return "HOA: v1\nStates: 1\nStart: 0\nAP: 1 \"c\"\ncontrollable-AP: 0\nAcceptance: 2 " + acceptance +
               "\n--BODY--\nState: 0\n[0] 0 {0}\n[!0] 0 {1}\n--END--\n";
    };
    BOOST_CHECK_EQUAL(winner(choose("Inf(1) | Fin(0)")), 0); // max odd
    BOOST_CHECK_EQUAL(winner(choose("Fin(1) & Inf(0)")), 0); // max even
    // The environment chooses: it can always avoid the good set.
    const auto env = "HOA: v1\nStates: 1\nStart: 0\nAP: 1 \"e\"\nAcceptance: 2 Inf(1) | Fin(0)\n--BODY--\n"
                     "State: 0\n[0] 0 {0}\n[!0] 0 {1}\n--END--\n";
    BOOST_CHECK_EQUAL(winner(env), 1);
}

BOOST_AUTO_TEST_CASE(RejectsNondeterministicOrIncomplete) {
    const auto game = [](const std::string &edges) {
        return "HOA: v1\nStates: 1\nStart: 0\nAP: 1 \"a\"\nAcceptance: 1 Inf(0)\n--BODY--\nState: 0\n" + edges +
               "--END--\n";
    };
    BOOST_CHECK_THROW(winner(game("[0] 0 {0}\n[t] 0\n")), GraphValidationError);
    BOOST_CHECK_THROW(winner(game("[0] 0 {0}\n")), GraphValidationError);
    BOOST_CHECK_EQUAL(winner(game("[0] 0 {0}\n[!0] 0\n")), 1); // the environment avoids set 0
}

BOOST_AUTO_TEST_SUITE_END()
