#include "libggg/arena/vertex_set.hpp"
#include <boost/test/unit_test.hpp>
#include <vector>

using ggg::arena::Vertex;
using ggg::arena::VertexSet;

namespace {

std::vector<Vertex> members(const VertexSet &set) {
    std::vector<Vertex> result;
    set.for_each([&](Vertex v) { result.push_back(v); });
    return result;
}

} // namespace

BOOST_AUTO_TEST_SUITE(ArenaTests)

BOOST_AUTO_TEST_CASE(VertexSetOperations) {
    // 130 vertices: three words, the last one partial
    VertexSet a(130);
    BOOST_CHECK(a.empty());
    for (const Vertex v : {0U, 63U, 64U, 129U}) {
        a.insert(v);
    }
    BOOST_CHECK(a.contains(63) && a.contains(64) && !a.contains(65));
    BOOST_CHECK((members(a) == std::vector<Vertex>{0, 63, 64, 129}));

    const VertexSet full(130, true);
    BOOST_CHECK_EQUAL(members(full).size(), 130);
    BOOST_CHECK_EQUAL(members(full).back(), 129);

    VertexSet b(130);
    b.insert(64);
    b.insert(100);
    VertexSet u = a;
    u |= b;
    BOOST_CHECK((members(u) == std::vector<Vertex>{0, 63, 64, 100, 129}));
    VertexSet i = a;
    i &= b;
    BOOST_CHECK((members(i) == std::vector<Vertex>{64}));
    VertexSet d = a;
    d -= b;
    BOOST_CHECK((members(d) == std::vector<Vertex>{0, 63, 129}));

    VertexSet complement = full;
    complement -= a;
    BOOST_CHECK_EQUAL(members(complement).size(), 126);
    complement |= a;
    BOOST_CHECK(members(complement) == members(full));
}

BOOST_AUTO_TEST_SUITE_END()
