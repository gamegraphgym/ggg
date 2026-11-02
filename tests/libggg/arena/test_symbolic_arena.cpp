#include "libggg/arena/sylvan_session.hpp"
#include <boost/test/unit_test.hpp>
#include <stdexcept>
#include <sylvan_obj.hpp>

using ggg::arena::SylvanSession;

namespace {

// One Sylvan session for all symbolic tests: Sylvan is a process-wide singleton.
const SylvanSession &session() {
    static const SylvanSession instance;
    return instance;
}

} // namespace

BOOST_AUTO_TEST_SUITE(SymbolicArenaTests)

BOOST_AUTO_TEST_CASE(SessionRunsOnLaceWorker) {
    double count = 0;
    session().run([&] { count = (sylvan::Bdd::bddVar(0) + sylvan::Bdd::bddVar(1)).SatCount(2); });
    BOOST_CHECK_EQUAL(count, 3);
    BOOST_CHECK_THROW(session().run([] { throw std::runtime_error("inside"); }), std::runtime_error);
    BOOST_CHECK_THROW(SylvanSession(), std::logic_error);
}

BOOST_AUTO_TEST_SUITE_END()
