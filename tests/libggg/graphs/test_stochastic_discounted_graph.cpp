#include "libggg/stochastic_discounted/graph.hpp"
#include <sstream>
#include <string>
#include <vector>

#include <boost/test/unit_test.hpp>

namespace {

// Bounds for EdgeWeightValidator (a local class cannot have static data members).
struct UnitInterval {
    static constexpr double Min = -1.0;
    static constexpr double Max = 1.0;
};

} // namespace

BOOST_AUTO_TEST_SUITE(StochasticDiscountedGraphTests)

BOOST_AUTO_TEST_CASE(CreateSimpleStochasticDiscountedGame) {
    using namespace ggg::stochastic_discounted::graph;

    Graph graph;

    // Add vertices: player 0, player 1, and probabilistic (player -1)
    auto v0 = add_vertex(graph, "player0", 0);
    auto v1 = add_vertex(graph, "player1", 1);
    auto v2 = add_vertex(graph, "probabilistic", -1);

    // Add edges: normal edges with discount/weight, probabilistic edges with probability
    auto [edge01, success01] = add_edge(graph, v0, v1, "edge_0_1", 10.0, 0.9, 0.0);
    auto [edge12, success12] = add_edge(graph, v1, v2, "edge_1_2", -3.0, 0.8, 0.0);
    auto [edge20, success20] = add_edge(graph, v2, v0, "edge_2_0", 0.0, 0.0, 0.6);
    auto [edge21, success21] = add_edge(graph, v2, v1, "edge_2_1", 0.0, 0.0, 0.4);

    BOOST_TEST(success01);
    BOOST_TEST(success12);
    BOOST_TEST(success20);
    BOOST_TEST(success21);

    // Test vertex properties
    BOOST_TEST(graph[v0].name == "player0");
    BOOST_TEST(graph[v0].player == 0);
    BOOST_TEST(graph[v1].name == "player1");
    BOOST_TEST(graph[v1].player == 1);
    BOOST_TEST(graph[v2].name == "probabilistic");
    BOOST_TEST(graph[v2].player == -1);

    // Test edge properties
    BOOST_TEST(graph[edge01].weight == 10.0);
    BOOST_TEST(graph[edge01].discount == 0.9);
    BOOST_TEST(graph[edge12].weight == -3.0);
    BOOST_TEST(graph[edge12].discount == 0.8);
    BOOST_TEST(graph[edge20].probability == 0.6);
    BOOST_TEST(graph[edge21].probability == 0.4);
}

BOOST_AUTO_TEST_CASE(ValidGraphTest) {
    using namespace ggg::stochastic_discounted::graph;

    Graph graph;

    // Create a valid graph
    auto v0 = add_vertex(graph, "v0", 0);
    auto v1 = add_vertex(graph, "v1", 1);
    auto v2 = add_vertex(graph, "v2", -1);

    // Add valid edges
    add_edge(graph, v0, v1, "edge_0_1", 5.0, 0.9, 0.0);
    add_edge(graph, v1, v2, "edge_1_2", -2.0, 0.8, 0.0);
    add_edge(graph, v2, v0, "edge_2_0", 0.0, 0.0, 0.7);
    add_edge(graph, v2, v1, "edge_2_1", 0.0, 0.0, 0.3);

    BOOST_CHECK_NO_THROW(StandardValidator::validate(graph));
}

BOOST_AUTO_TEST_CASE(InvalidGraphTests) {
    using namespace ggg::stochastic_discounted::graph;

    // Test invalid player
    {
        Graph graph;
        auto v0 = add_vertex(graph, "v0", 2); // Invalid player
        add_edge(graph, v0, v0, "self", 1.0, 0.5, 0.0);
        BOOST_CHECK_THROW(StandardValidator::validate(graph), ggg::graphs::GraphValidationError);
    }

    // Test invalid probabilities that don't sum to 1
    {
        Graph graph;
        auto v0 = add_vertex(graph, "v0", 0);
        auto v1 = add_vertex(graph, "v1", 1);
        auto v2 = add_vertex(graph, "v2", -1);

        add_edge(graph, v0, v2, "edge_0_2", 1.0, 0.5, 0.0);
        add_edge(graph, v2, v0, "edge_2_0", 0.0, 0.0, 0.6);
        add_edge(graph, v2, v1, "edge_2_1", 0.0, 0.0, 0.3); // Sum = 0.9, should be 1.0

        BOOST_CHECK_THROW(StandardValidator::validate(graph), ggg::graphs::GraphValidationError);
    }
}

BOOST_AUTO_TEST_CASE(NonProbabilisticVerticesTest) {
    using namespace ggg::stochastic_discounted::graph;

    Graph graph;

    auto v0 = add_vertex(graph, "player0", 0);
    auto v1 = add_vertex(graph, "player1", 1);
    auto v2 = add_vertex(graph, "probabilistic1", -1);
    auto v3 = add_vertex(graph, "probabilistic2", -1);

    // Count non-probabilistic vertices
    int count = 0;
    for (const auto &vertex : get_non_probabilistic_vertices(graph)) {
        BOOST_TEST(graph[vertex].player != -1);
        count++;
    }
    BOOST_TEST(count == 2); // Should have exactly 2 non-probabilistic vertices
}

BOOST_AUTO_TEST_CASE(ReachableThroughProbabilisticTest) {
    using namespace ggg::stochastic_discounted::graph;

    Graph graph;

    // Create a graph: v0 -> v1 (prob) -> {v2: 0.7, v3: 0.3}
    auto v0 = add_vertex(graph, "start", 0);
    auto v1 = add_vertex(graph, "prob", -1);
    auto v2 = add_vertex(graph, "end1", 1);
    auto v3 = add_vertex(graph, "end2", 0);

    add_edge(graph, v0, v1, "edge_0_1", 1.0, 0.5, 0.0);
    add_edge(graph, v1, v2, "edge_1_2", 0.0, 0.0, 0.7);
    add_edge(graph, v1, v3, "edge_1_3", 0.0, 0.0, 0.3);

    auto reachable = get_reachable_through_probabilistic(graph, get_probabilistic_distributions(graph), v0, v1);

    // v0 should reach v2 with probability 0.7 and v3 with probability 0.3
    BOOST_TEST(reachable.size() == 2);
    BOOST_TEST(reachable[v2] == 0.7);
    BOOST_TEST(reachable[v3] == 0.3);
}

BOOST_AUTO_TEST_CASE(ReachableThroughProbabilisticComplexTest) {
    using namespace ggg::stochastic_discounted::graph;

    Graph graph;

    // Create a more complex graph: v0 -> v1 (prob) -> {v2 (prob): 0.6, v4: 0.4}
    //                                      v2 (prob) -> {v3: 0.5, v4: 0.5}
    auto v0 = add_vertex(graph, "start", 0);
    auto v1 = add_vertex(graph, "prob1", -1);
    auto v2 = add_vertex(graph, "prob2", -1);
    auto v3 = add_vertex(graph, "end1", 1);
    auto v4 = add_vertex(graph, "end2", 0);

    add_edge(graph, v0, v1, "edge_0_1", 1.0, 0.5, 0.0);
    add_edge(graph, v1, v2, "edge_1_2", 0.0, 0.0, 0.6);
    add_edge(graph, v1, v4, "edge_1_4", 0.0, 0.0, 0.4);
    add_edge(graph, v2, v3, "edge_2_3", 0.0, 0.0, 0.5);
    add_edge(graph, v2, v4, "edge_2_4", 0.0, 0.0, 0.5);

    auto reachable = get_reachable_through_probabilistic(graph, get_probabilistic_distributions(graph), v0, v1);

    // v0 should reach:
    // v3 with probability 0.6 * 0.5 = 0.3
    // v4 with probability 0.4 + 0.6 * 0.5 = 0.7
    BOOST_TEST(reachable.size() == 2);
    BOOST_TEST(reachable[v3] == 0.3);
    BOOST_TEST(reachable[v4] == 0.7);
}

BOOST_AUTO_TEST_CASE(ProbabilisticDistributionsDiamondAndSelfLoop) {
    using namespace ggg::stochastic_discounted::graph;

    Graph graph;

    // c -> {d: 0.5, a: 0.5}, a -> d, d -> {d: 0.5, p: 0.25, q: 0.25}: a diamond and a self-loop.
    auto p = add_vertex(graph, "p", 0);
    auto q = add_vertex(graph, "q", 1);
    auto c = add_vertex(graph, "c", -1);
    auto a = add_vertex(graph, "a", -1);
    auto d = add_vertex(graph, "d", -1);
    add_edge(graph, c, d, "", 0.0, 0.0, 0.5);
    add_edge(graph, c, a, "", 0.0, 0.0, 0.5);
    add_edge(graph, a, d, "", 0.0, 0.0, 1.0);
    add_edge(graph, d, d, "", 0.0, 0.0, 0.5);
    add_edge(graph, d, p, "", 0.0, 0.0, 0.25);
    add_edge(graph, d, q, "", 0.0, 0.0, 0.25);

    const auto dist = get_probabilistic_distributions(graph);
    for (const auto v : {c, a, d}) {
        BOOST_TEST(dist[v].size() == 2);
        BOOST_TEST(dist[v].at(p) == 0.5, boost::test_tools::tolerance(1e-12));
        BOOST_TEST(dist[v].at(q) == 0.5, boost::test_tools::tolerance(1e-12));
    }
    BOOST_TEST(dist[p].at(p) == 1.0);
}

BOOST_AUTO_TEST_CASE(ProbabilisticDistributionsCycleWithExit) {
    using namespace ggg::stochastic_discounted::graph;

    Graph graph;

    // a -> {b: 0.5, p: 0.5}, b -> {a: 0.5, q: 0.5}: x(a) = 0.5 p + 0.5 x(b), x(b) = 0.5 q + 0.5 x(a).
    auto p = add_vertex(graph, "p", 0);
    auto q = add_vertex(graph, "q", 1);
    auto a = add_vertex(graph, "a", -1);
    auto b = add_vertex(graph, "b", -1);
    add_edge(graph, a, b, "", 0.0, 0.0, 0.5);
    add_edge(graph, a, p, "", 0.0, 0.0, 0.5);
    add_edge(graph, b, a, "", 0.0, 0.0, 0.5);
    add_edge(graph, b, q, "", 0.0, 0.0, 0.5);
    add_edge(graph, p, a, "", 1.0, 0.5, 0.0);
    add_edge(graph, q, b, "", 1.0, 0.5, 0.0);

    StandardValidator::validate(graph);
    const auto dist = get_probabilistic_distributions(graph);
    BOOST_TEST(dist[a].at(p) == 2.0 / 3.0, boost::test_tools::tolerance(1e-12));
    BOOST_TEST(dist[a].at(q) == 1.0 / 3.0, boost::test_tools::tolerance(1e-12));
    BOOST_TEST(dist[b].at(p) == 1.0 / 3.0, boost::test_tools::tolerance(1e-12));
    BOOST_TEST(dist[b].at(q) == 2.0 / 3.0, boost::test_tools::tolerance(1e-12));
}

BOOST_AUTO_TEST_CASE(ValidatorRejectsClosedProbabilisticCycle) {
    using namespace ggg::stochastic_discounted::graph;

    Graph graph;

    // p enters the cycle a <-> b, which never leads back to a player vertex.
    auto p = add_vertex(graph, "p", 0);
    auto a = add_vertex(graph, "a", -1);
    auto b = add_vertex(graph, "b", -1);
    add_edge(graph, p, a, "", 1.0, 0.5, 0.0);
    add_edge(graph, a, b, "", 0.0, 0.0, 1.0);
    add_edge(graph, b, a, "", 0.0, 0.0, 1.0);

    BOOST_CHECK_THROW(StandardValidator::validate(graph), ggg::graphs::GraphValidationError);
}

BOOST_AUTO_TEST_CASE(WriteParseRoundTripPreservesProbabilityPrecision) {
    using namespace ggg::stochastic_discounted::graph;

    Graph graph;

    auto stochastic = add_vertex(graph, "s", -1);

    std::vector<Vertex> players;
    players.reserve(7);
    for (int i = 0; i < 7; ++i) {
        players.push_back(add_vertex(graph, "p" + std::to_string(i), i % 2));
    }

    // Ensure every non-probabilistic vertex has a valid outgoing edge.
    for (std::size_t i = 0; i < players.size(); ++i) {
        add_edge(graph, players[i], stochastic, "p_to_s_" + std::to_string(i),
                 static_cast<double>(i), 0.95, 0.0);
    }

    // These values are intentionally high-precision. With default stream precision,
    // they can round so that the outgoing sum deviates from 1 by ~1e-6.
    const std::vector<double> probs = {
        0.123456789,
        0.123456789,
        0.123456789,
        0.123456789,
        0.123456789,
        0.123456789,
        1.0 - (6.0 * 0.123456789)};

    for (std::size_t i = 0; i < players.size(); ++i) {
        add_edge(graph, stochastic, players[i], "s_to_p_" + std::to_string(i),
                 0.0, 0.0, probs[i]);
    }

    std::stringstream buffer;
    write_dot(graph, buffer);

    auto parsed = parse_dot(buffer);
    BOOST_REQUIRE(parsed != nullptr);
    BOOST_CHECK_NO_THROW(StandardValidator::validate(*parsed));
}

BOOST_AUTO_TEST_CASE(NonFiniteNumbersRejected) {
    using namespace ggg::stochastic_discounted::graph;

    // Issue #58: NaN and infinite numbers passed validation and broke the solvers.
    const std::vector<std::string> games = {
        "digraph G { a [player=0]; a -> a [weight=1, discount=nan]; }",
        "digraph G { a [player=0]; a -> a [weight=inf, discount=0.5]; }",
        "digraph G { a [player=0]; a -> a [weight=nan, discount=0.5]; }",
        "digraph G { a [player=0]; p [player=-1]; a -> p [discount=0.5]; p -> a [probability=nan];"
        " p -> p [probability=1]; }",
    };
    for (const auto &text : games) {
        std::istringstream in(text);
        auto graph = parse_dot(in);
        BOOST_REQUIRE_MESSAGE(graph != nullptr, text);
        BOOST_CHECK_THROW(StandardValidator::validate(*graph), ggg::graphs::GraphValidationError);
    }
}

BOOST_AUTO_TEST_CASE(EdgeWeightBounds) {
    using namespace ggg::stochastic_discounted::graph;
    using ggg::graphs::weight_utilities::EdgeWeightValidator;

    const auto game = [](const std::string &weight) {
        std::istringstream in("digraph G { a [player=0]; a -> a [weight=" + weight + ", discount=0.5]; }");
        return parse_dot(in);
    };
    BOOST_CHECK_NO_THROW(EdgeWeightValidator<UnitInterval>::validate(*game("-1")));
    BOOST_CHECK_THROW(EdgeWeightValidator<UnitInterval>::validate(*game("1.5")), ggg::graphs::GraphValidationError);
    BOOST_CHECK_NO_THROW(EdgeWeightValidator<>::validate(*game("1e300")));
}

BOOST_AUTO_TEST_SUITE_END()
