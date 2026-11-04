#include "libggg/arena/arena.hpp"
#include "libggg/arena/attractor.hpp"
#include "libggg/arena/vertex_set.hpp"
#include "libggg/graphs/player_utilities.hpp"
#include "libggg/parity/graph.hpp"
#include "libggg/stochastic_discounted/graph.hpp"
#include <boost/test/unit_test.hpp>
#include <algorithm>
#include <random>
#include <set>
#include <span>
#include <string>
#include <utility>
#include <vector>

using ggg::arena::Vertex;
using ggg::arena::VertexSet;

namespace {

std::vector<Vertex> members(const VertexSet &set) {
    std::vector<Vertex> result;
    set.for_each([&](Vertex v) { result.push_back(v); });
    return result;
}

std::vector<std::pair<Vertex, Vertex>> moves(const ggg::arena::MoveList &list) {
    std::vector<std::pair<Vertex, Vertex>> result;
    list.for_each([&](Vertex from, Vertex to) { result.emplace_back(from, to); });
    std::ranges::sort(result);
    return result;
}

} // namespace

BOOST_AUTO_TEST_SUITE(ArenaTests)

BOOST_AUTO_TEST_CASE(VertexSetOperations) {
    // 130 vertices: three words, the last one partial
    VertexSet a(130);
    BOOST_CHECK(a.empty());
    VertexSet beyond_first_word(130);
    beyond_first_word.insert(100);
    BOOST_CHECK(!beyond_first_word.empty());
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
    BOOST_CHECK_EQUAL(arena.num_edges(), 4);
    BOOST_CHECK_EQUAL(arena.first_out_edge(1), 2); // edges in order a->b, a->c, b->a, c->c
    const auto in_c = arena.in_edges(2);
    BOOST_CHECK((std::vector<std::size_t>(in_c.begin(), in_c.end()) == std::vector<std::size_t>{1, 3}));

    VertexSet within = arena.empty_set();
    within.insert(2);
    BOOST_CHECK_EQUAL(arena.successor_in(0, within), 2);
    BOOST_CHECK_EQUAL(arena.successor_in(1, within), ggg::arena::NO_VERTEX);

    const auto priority = ggg::arena::vertex_labels(graph, [](const auto &p) { return p.priority; });
    BOOST_CHECK((priority == std::vector<int>{2, 1, 0}));
    const auto by_priority = ggg::arena::label_sets(arena, priority);
    BOOST_REQUIRE_EQUAL(by_priority.size(), 3);
    BOOST_CHECK((members(by_priority.at(1)) == std::vector<Vertex>{1}));
    BOOST_CHECK((members(arena.owned_by(1)) == std::vector<Vertex>{1, 2}));
    // cpre of {c}: a (player 0) can move to c but player 1 cannot force it, unless within excludes b.
    VertexSet ac = arena.empty_set();
    ac.insert(0);
    ac.insert(2);
    BOOST_CHECK((members(arena.cpre(0, within, arena.full_set())) == std::vector<Vertex>{0, 2}));
    BOOST_CHECK((members(arena.cpre(1, within, arena.full_set())) == std::vector<Vertex>{2}));
    BOOST_CHECK((members(arena.cpre(1, within, ac)) == std::vector<Vertex>{0, 2}));
}

// Edge labels line up with successors (via first_out_edge) and with predecessors (via in_edges).
BOOST_AUTO_TEST_CASE(EdgeLabels) {
    using namespace ggg::stochastic_discounted::graph;
    Graph graph;
    const auto a = add_vertex(graph, "a", 0);
    const auto b = add_vertex(graph, "b", 1);
    const auto c = add_vertex(graph, "c", -1);
    add_edge(graph, a, b, "", 1.0, 0.5, 0.0);
    add_edge(graph, a, c, "", 2.0, 0.6, 0.0);
    add_edge(graph, b, a, "", 3.0, 0.7, 0.0);
    add_edge(graph, c, a, "", 0.0, 0.0, 0.25);
    add_edge(graph, c, b, "", 0.0, 0.0, 0.75);

    const auto game = ggg::arena::make_arena(graph);
    BOOST_CHECK_EQUAL(game.owner(2), -1);
    const auto weight = ggg::arena::edge_labels(graph, game, [](const auto &p) { return p.weight; });
    const auto discount = ggg::arena::edge_labels(graph, game, [](const auto &p) { return p.discount; });
    const auto probability = ggg::arena::edge_labels(graph, game, [](const auto &p) { return p.probability; });
    BOOST_REQUIRE_EQUAL(weight.size(), 5);

    // Every Boost edge's labels are found at the id of (source, target) in the arena, both ways.
    const auto [edges_begin, edges_end] = boost::edges(graph);
    for (const auto edge : boost::make_iterator_range(edges_begin, edges_end)) {
        const auto source = static_cast<ggg::arena::Vertex>(boost::source(edge, graph));
        const auto target = static_cast<ggg::arena::Vertex>(boost::target(edge, graph));
        const auto succ = game.successors(source);
        const auto k = std::find(succ.begin(), succ.end(), target) - succ.begin();
        const auto forward = game.first_out_edge(source) + k;
        const auto pred = game.predecessors(target);
        const auto backward = game.in_edges(target)[std::find(pred.begin(), pred.end(), source) - pred.begin()];
        BOOST_CHECK_EQUAL(forward, backward);
        BOOST_CHECK_EQUAL(weight[forward], graph[edge].weight);
        BOOST_CHECK_EQUAL(discount[forward], graph[edge].discount);
        BOOST_CHECK_EQUAL(probability[forward], graph[edge].probability);
    }
}

// The arena attractor agrees with graphs::player_utilities::compute_attractor and with the generic
// attractor (least fixed point of cpre) on random games and subgames, and both strategies stay in the attractor and reach the target.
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

        ggg::arena::MoveList strategy;
        const VertexSet attr = compute_attractor(arena, target, player, within, &strategy);
        const auto ref = ggg::graphs::player_utilities::compute_attractor(graph, target_ref, player, &within_ref).first;
        const auto got = members(attr);
        BOOST_CHECK_EQUAL_COLLECTIONS(got.begin(), got.end(), ref.begin(), ref.end());
        if (round % 2 == 0) { // within is the whole arena: the paper-shaped overload gives the same set and strategy
            const auto [paper_attr, paper_strategy] = compute_attractor(arena, target, player);
            BOOST_CHECK(members(paper_attr) == got);
            BOOST_CHECK(moves(paper_strategy) == moves(strategy));
        }
        // The generic least fixed point of cpre computes the same set as the explicit override.
        ggg::arena::MoveList generic_strategy;
        const auto generic =
            members(ggg::arena::compute_attractor<ggg::arena::ExplicitArena>(arena, target, player, within, &generic_strategy));
        BOOST_CHECK_EQUAL_COLLECTIONS(generic.begin(), generic.end(), got.begin(), got.end());

        // max_label over per-value sets agrees with the explicit overload over the flat array.
        if (!within.empty()) {
            std::vector<int> labels(n);
            for (auto &label : labels) {
                label = static_cast<int>(gen() % 5);
            }
            const auto [top, top_set] = ggg::arena::max_label(arena, labels, within);
            const auto [top_generic, top_set_generic] =
                ggg::arena::max_label(arena, ggg::arena::label_sets(arena, labels), within);
            BOOST_CHECK_EQUAL(top, top_generic);
            BOOST_CHECK((members(top_set) == members(top_set_generic)));
        }
        // So does max_label over the bits of the labels, for few and many values.
        if (!within.empty()) {
            std::vector<int> labels(n);
            const unsigned values = round % 4 == 0 ? 1 : 1 + (gen() % 300);
            for (auto &label : labels) {
                label = static_cast<int>(gen() % values);
            }
            const auto [top_bits, top_set_bits] =
                ggg::arena::max_label(arena, ggg::arena::label_bits(arena, labels), within);
            const auto [top, top_set] = ggg::arena::max_label(arena, labels, within);
            const auto [top_generic, top_set_generic] =
                ggg::arena::max_label(arena, ggg::arena::label_sets(arena, labels), within);
            BOOST_CHECK_EQUAL(top_bits, top);
            BOOST_CHECK_EQUAL(top_bits, top_generic);
            BOOST_CHECK((members(top_set_bits) == members(top_set)));
            BOOST_CHECK((members(top_set_bits) == members(top_set_generic)));
        }

        // Both strategies have one move per attracted player vertex, and following it reaches the target.
        for (const auto *moves : {&strategy, &generic_strategy}) {
            std::vector<Vertex> move(n, ggg::arena::NO_VERTEX);
            moves->for_each([&](Vertex from, Vertex to) {
                BOOST_REQUIRE_EQUAL(move[from], ggg::arena::NO_VERTEX);
                move[from] = to;
            });
            attr.for_each([&](Vertex v) {
                if (arena.owner(v) != player || target.contains(v)) {
                    BOOST_CHECK_EQUAL(move[v], ggg::arena::NO_VERTEX);
                    return;
                }
                Vertex at = v;
                for (int steps = 0; steps <= n && !target.contains(at); ++steps) {
                    if (arena.owner(at) != player) {
                        break; // attracted opponent vertex: all its moves stay in the attractor (checked by equality)
                    }
                    const auto succ = arena.successors(at);
                    BOOST_REQUIRE(std::find(succ.begin(), succ.end(), move[at]) != succ.end());
                    BOOST_REQUIRE(attr.contains(move[at]));
                    at = move[at];
                }
                BOOST_CHECK(target.contains(at) || arena.owner(at) != player);
            });
        }
    }
}

// MoveList: union, restriction to a domain, and ExplicitArena::moves.
BOOST_AUTO_TEST_CASE(MoveListOperations) {
    // 0 (player 0) -> 1, 2; 1 (player 1) -> 0; 2 (player 0) -> 2
    const ggg::arena::ExplicitArena arena({0, 1, 0}, {0, 2, 3, 4}, {1, 2, 0, 2});
    const auto list = [](const ggg::arena::MoveList &moves) {
        std::vector<std::pair<Vertex, Vertex>> result;
        moves.for_each([&](Vertex from, Vertex to) { result.emplace_back(from, to); });
        return result;
    };
    VertexSet into = arena.empty_set();
    into.insert(2);
    // Player 0's vertices with a move into {2}: 0 -> 2 and 2 -> 2; vertex 1 belongs to player 1.
    auto moves = arena.moves(0, arena.full_set(), into);
    BOOST_CHECK((list(moves) == std::vector<std::pair<Vertex, Vertex>>{{0, 2}, {2, 2}}));
    moves |= arena.moves(1, arena.full_set(), arena.full_set());
    BOOST_CHECK_EQUAL(list(moves).size(), 3);
    VertexSet domain = arena.empty_set();
    domain.insert(1);
    domain.insert(2);
    moves.restrict_to(domain);
    BOOST_CHECK((list(moves) == std::vector<std::pair<Vertex, Vertex>>{{2, 2}, {1, 0}}));
    BOOST_CHECK(arena.empty_edges().empty());
}

BOOST_AUTO_TEST_SUITE_END()
