#include "libggg/arena/arena.hpp"
#include "libggg/arena/attractor.hpp"
#include "libggg/arena/vertex_set.hpp"
#include "libggg/graphs/player_utilities.hpp"
#include "libggg/parity/graph.hpp"
#include <boost/test/unit_test.hpp>
#include <algorithm>
#include <random>
#include <set>
#include <span>
#include <string>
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

// The arena attractor agrees with graphs::player_utilities::compute_attractor on random games
// and subgames, and its strategy moves stay in the attractor and reach the target.
BOOST_AUTO_TEST_CASE(AttractorMatchesReference) {
    using ggg::parity::graph::Graph;
    std::mt19937 gen(42);
    for (int round = 0; round < 200; ++round) {
        const int n = 1 + static_cast<int>(gen() % 30);
        Graph graph;
        for (int v = 0; v < n; ++v) {
            ggg::parity::graph::add_vertex(graph, std::to_string(v), static_cast<int>(gen() % 2), 0);
        }
        for (int v = 0; v < n; ++v) {
            for (int k = 1 + static_cast<int>(gen() % 3); k > 0; --k) {
                ggg::parity::graph::add_edge(graph, v, gen() % n, ""); // duplicates are dropped (setS)
            }
        }
        const auto arena = ggg::arena::make_arena(graph);

        VertexSet within = arena.empty_set();
        std::set<std::size_t> within_ref;
        VertexSet target = arena.empty_set();
        std::set<std::size_t> target_ref;
        for (Vertex v = 0; v < static_cast<Vertex>(n); ++v) {
            if (round % 2 == 0 || gen() % 4 != 0) {
                within.insert(v);
                within_ref.insert(v);
                if (gen() % 5 == 0) {
                    target.insert(v);
                    target_ref.insert(v);
                }
            }
        }
        const int player = round % 3 == 0 ? 1 : 0;

        std::vector<Vertex> strategy(n, ggg::arena::NO_VERTEX);
        const VertexSet attr = attractor(arena, player, target, within, &strategy);
        const auto ref = ggg::graphs::player_utilities::compute_attractor(graph, target_ref, player, &within_ref).first;
        const auto got = members(attr);
        BOOST_CHECK_EQUAL_COLLECTIONS(got.begin(), got.end(), ref.begin(), ref.end());

        // Following the strategy from any attracted player vertex reaches the target.
        attr.for_each([&](Vertex v) {
            if (arena.owner(v) != player || target.contains(v)) {
                BOOST_CHECK_EQUAL(strategy[v], ggg::arena::NO_VERTEX);
                return;
            }
            Vertex at = v;
            for (int steps = 0; steps <= n && !target.contains(at); ++steps) {
                if (arena.owner(at) != player) {
                    break; // attracted opponent vertex: all its moves stay in the attractor (checked by equality)
                }
                const auto succ = arena.successors(at);
                BOOST_REQUIRE(std::find(succ.begin(), succ.end(), strategy[at]) != succ.end());
                BOOST_REQUIRE(attr.contains(strategy[at]));
                at = strategy[at];
            }
            BOOST_CHECK(target.contains(at) || arena.owner(at) != player);
        });
    }
}

BOOST_AUTO_TEST_SUITE_END()
