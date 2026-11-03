#include "libggg/arena/reachability_example.hpp"
#include <boost/test/unit_test.hpp>

using namespace reachability;

BOOST_AUTO_TEST_SUITE(ReachabilityExampleTests)

BOOST_AUTO_TEST_CASE(OnExplicitArena) {
    BOOST_CHECK(player0_wins<ggg::arena::ExplicitArena>(example_game(true)));
    BOOST_CHECK(!player0_wins<ggg::arena::ExplicitArena>(example_game(false)));
}

BOOST_AUTO_TEST_SUITE_END()
