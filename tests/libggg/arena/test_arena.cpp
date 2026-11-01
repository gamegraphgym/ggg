#include "libggg/arena/arena.hpp"
#include "libggg/arena/vertex_set.hpp"
#include "libggg/parity/graph.hpp"
#include <boost/test/unit_test.hpp>
#include <span>
#include <vector>

using ggg::arena::ExplicitArena;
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

BOOST_AUTO_TEST_CASE(MakeArenaFromGraph) {
    using ggg::parity::graph::add_edge;
    using ggg::parity::graph::add_vertex;
    ggg::parity::graph::Graph graph;
    const auto a = add_vertex(graph, "a", 0, 2);
    const auto b = add_vertex(graph, "b", 1, 1);
    const auto c = add_vertex(graph, "c", 1, 0);
    add_edge(graph, a, b, "");
    add_edge(graph, a, c, "");
    add_edge(graph, b, a, "");
    add_edge(graph, c, c, "");

    const auto arena = ggg::arena::make_arena(graph);
    const auto vec = [](std::span<const Vertex> s) { return std::vector<Vertex>(s.begin(), s.end()); };
    BOOST_CHECK_EQUAL(arena.num_vertices(), 3);
    BOOST_CHECK_EQUAL(arena.owner(0), 0);
    BOOST_CHECK_EQUAL(arena.owner(2), 1);
    BOOST_CHECK((vec(arena.successors(0)) == std::vector<Vertex>{1, 2}));
    BOOST_CHECK((vec(arena.successors(2)) == std::vector<Vertex>{2}));
    BOOST_CHECK((vec(arena.predecessors(0)) == std::vector<Vertex>{1}));
    BOOST_CHECK((vec(arena.predecessors(2)) == std::vector<Vertex>{0, 2}));

    VertexSet within = arena.empty_set();
    within.insert(2);
    BOOST_CHECK_EQUAL(arena.successor_in(0, within), 2);
    BOOST_CHECK_EQUAL(arena.successor_in(1, within), ggg::arena::NO_VERTEX);

    const auto priority = ggg::arena::vertex_labels(graph, [](const auto &p) { return p.priority; });
    BOOST_CHECK((priority == std::vector<int>{2, 1, 0}));
}

BOOST_AUTO_TEST_SUITE_END()
