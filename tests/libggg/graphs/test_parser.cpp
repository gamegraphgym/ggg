#include "libggg/graphs/graph_utilities.hpp"
#include <boost/test/unit_test.hpp>
#include <sstream>

// Define a test graph type with player and priority attributes
namespace test_graph {

#define TEST_VERTEX_FIELDS(X) \
    X(std::string, name, "")  \
    X(int, player, -1)        \
    X(int, priority, -1)

#define TEST_EDGE_FIELDS(X) \
    X(std::string, label, "")

#define TEST_GRAPH_FIELDS(X) /* none */

DEFINE_GAME_GRAPH(TEST_VERTEX_FIELDS, TEST_EDGE_FIELDS, TEST_GRAPH_FIELDS)

#undef TEST_VERTEX_FIELDS
#undef TEST_EDGE_FIELDS
#undef TEST_GRAPH_FIELDS

} // namespace test_graph

// A graph type with fields of each kind, declared out of alphabetical order, and graph fields.
namespace titled_graph {

#define TITLED_VERTEX_FIELDS(X) \
    X(std::string, name, "")    \
    X(int, zeta, 0)             \
    X(double, alpha, 0.0)

#define TITLED_EDGE_FIELDS(X) \
    X(std::string, label, "")

#define TITLED_GRAPH_FIELDS(X) \
    X(std::string, title, "")  \
    X(int, seed, 0)

DEFINE_GAME_GRAPH(TITLED_VERTEX_FIELDS, TITLED_EDGE_FIELDS, TITLED_GRAPH_FIELDS)

#undef TITLED_VERTEX_FIELDS
#undef TITLED_EDGE_FIELDS
#undef TITLED_GRAPH_FIELDS

} // namespace titled_graph

namespace {

// Each vertex in order as [name player priority], followed by its out-edges as ->target(label).
std::string read(const std::string &dot) {
    std::istringstream input(dot);
    const auto graph = test_graph::parse_dot(input);
    std::string out;
    const auto [vertices_begin, vertices_end] = boost::vertices(*graph);
    for (const auto v : boost::make_iterator_range(vertices_begin, vertices_end)) {
        const auto &p = (*graph)[v];
        out += "[" + p.name + " " + std::to_string(p.player) + " " + std::to_string(p.priority) + "]";
        const auto [edges_begin, edges_end] = boost::out_edges(v, *graph);
        for (const auto e : boost::make_iterator_range(edges_begin, edges_end)) {
            out += "->" + (*graph)[boost::target(e, *graph)].name + "(" + (*graph)[e].label + ")";
        }
    }
    return out;
}

} // namespace

BOOST_AUTO_TEST_SUITE(ParserTests)

// As Boost's read_graphviz() did: vertices in the order of their sorted DOT ids, implicit ones included.
BOOST_AUTO_TEST_CASE(DotVerticesInSortedIdOrder) {
    BOOST_CHECK_EQUAL(read("digraph G { v2 [player=0]; v10 [player=1]; v1; v1 -> z; v1 -> a; v2 -> v10; }"),
                      "[a -1 -1][v1 -1 -1]->a()->z()[v10 1 -1][v2 0 -1]->v10()[z -1 -1]");
}

// As Boost's read_graphviz() did: an empty value is the type's default, and only an attribute's last value counts.
BOOST_AUTO_TEST_CASE(DotValues) {
    BOOST_CHECK_EQUAL(read("digraph G { a [player=\"\"]; b [player=x, player=1]; }"), "[a 0 -1][b 1 -1]");
    // numerals have no exponent: 1e3 is 1 and an attribute e3; an attribute without a value is "true"
    BOOST_CHECK_EQUAL(read("digraph G { a -> b [label=1e3]; c [label]; d -> e [label=-.5]; }"),
                      "[a -1 -1]->b(1)[b -1 -1][c -1 -1][d -1 -1]->e(-.5)[e -1 -1]");
}

BOOST_AUTO_TEST_CASE(DotLexicalDetails) {
    // quotes: \" is a quote, a backslash before a line feed is dropped with it, other backslashes stay, + concatenates
    BOOST_CHECK_EQUAL(read("digraph G { a [name=\"x\\\"y\\\\z\" + \"w\\\nv\"]; b [name=\"p\\\\\nq\"]; }"),
                      "[x\"y\\\\zwv -1 -1][p\\q -1 -1]");
    // comments: // and lines starting with # (both up to a line feed, carriage return or form feed), and /* */
    BOOST_CHECK_EQUAL(read("# 1\ndigraph G { a; /* x\n */ b // y\r c;\r# z\fd; }"), "[a -1 -1][b -1 -1][c -1 -1][d -1 -1]");
}

BOOST_AUTO_TEST_CASE(DotErrors) {
    // malformed, or outside the supported subset (strict and undirected graphs, node and edge defaults, subgraphs,
    // ports, HTML strings, '#' not at the start of a line, backslashes outside quotes, keywords as attribute names)
    for (const char *dot : {"", "digraph G { a;", "digraph G { a; };", "digraph G { a -> b; a -> b; }",
                            "digraph G { a [player=3.0]; }", "digraph G { \xc3\xa9; }", "graph G { a -- b; }",
                            "digraph G { a -- b; }", "strict digraph G { a; }", "digraph G { subgraph s { a; } }",
                            "digraph G { {a} -> b; }", "digraph G { a:p -> b; }", "digraph G { a [label=<b>]; }",
                            "digraph G { node [player=1]; a; }", "digraph G { edge [label=x]; a -> b; }",
                            "digraph G { graph; }", " # line\ndigraph G { a; }", "digraph G { a; # x\n}",
                            "digraph G { a;\\\nb; }", "digraph G { a [graph=1]; }"}) {
        BOOST_CHECK_THROW(read(dot), ggg::graphs::ParseError);
    }
}

// A read error must reach the caller, not cut the input short (it would otherwise parse as this complete game).
BOOST_AUTO_TEST_CASE(DotReadErrorIsReported) {
    struct FailingBuffer : std::streambuf {
        std::string text = "digraph G { a; }";
        FailingBuffer() { setg(text.data(), text.data(), text.data() + text.size()); }
        int_type underflow() override { throw std::ios_base::failure("read error"); }
    } buffer;
    std::istream in(&buffer);
    BOOST_CHECK_THROW(test_graph::parse_dot(in), std::ios_base::failure);
}

// As Boost's write_graphviz() wrote it: fields by name, values quoted only when needed, two spaces before an edge's
// attributes; graph fields, which Boost could not write, as k=v;.
BOOST_AUTO_TEST_CASE(DotWriteFormat) {
    titled_graph::Graph g;
    const auto a = titled_graph::add_vertex(g, "a", 3, 0.5);
    const auto b = titled_graph::add_vertex(g, "b c", 0, -1.0);
    titled_graph::add_edge(g, a, b, "");
    g[boost::graph_bundle].title = "x y";
    g[boost::graph_bundle].seed = 7;
    std::stringstream out;
    titled_graph::write_dot(g, out);
    BOOST_CHECK_EQUAL(out.str(), "digraph G {\nseed=7;\ntitle=\"x y\";\na [alpha=0.5, zeta=3];\n\"b c\" [alpha=-1, zeta=0];\n"
                                 "a->\"b c\"  [label=\"\"];\n}\n");
    const auto parsed = titled_graph::parse_dot(out);
    BOOST_CHECK_EQUAL((*parsed)[boost::graph_bundle].title, "x y");
    BOOST_CHECK_EQUAL((*parsed)[boost::graph_bundle].seed, 7);
    BOOST_CHECK_EQUAL(boost::num_edges(*parsed), 1);
}

// A device error must be reported even for a graph small enough to stay in the stream's buffer.
BOOST_AUTO_TEST_CASE(DotWriteErrorIsReported) {
    struct FailingBuffer : std::stringbuf {
        int sync() override { return -1; }
    } buffer;
    std::ostream out(&buffer);
    titled_graph::Graph g;
    titled_graph::add_vertex(g, "a", 0, 0.0);
    BOOST_CHECK_THROW(titled_graph::write_dot(g, out), std::ios_base::failure);
}

BOOST_AUTO_TEST_CASE(TestParseValidGraph) {
    std::string dot_content = R"(
digraph TestGraph {
    v1 [name="vertex1", player=0, priority=2];
    v2 [name="vertex2", player=1, priority=3];
    v1 -> v2 [label="edge1"];
}
)";

    std::istringstream input(dot_content);
    auto graph = test_graph::parse_dot(input);

    BOOST_REQUIRE(graph != nullptr);
    BOOST_CHECK_EQUAL(boost::num_vertices(*graph), 2);
    BOOST_CHECK_EQUAL(boost::num_edges(*graph), 1);
}

BOOST_AUTO_TEST_CASE(TestParseUndefinedVertexInEdge) {
    // Edge references vertex v3 which is not defined
    // Boost GraphViz parser will auto-create v3 with default property values
    std::string dot_content = R"(
digraph TestGraph {
    v1 [name="vertex1", player=0, priority=2];
    v2 [name="vertex2", player=1, priority=3];
    v1 -> v3 [label="edge_to_undefined"];
}
)";

    std::istringstream input(dot_content);

    // Parser allows this - v3 will be auto-created with default (sentinel) values
    auto graph = test_graph::parse_dot(input);
    BOOST_REQUIRE(graph != nullptr);
    BOOST_CHECK_EQUAL(boost::num_vertices(*graph), 3);
    BOOST_CHECK_EQUAL(boost::num_edges(*graph), 1);

    // Find v3 and verify it has default/sentinel values
    bool found_v3 = false;
    const auto [vertices_begin, vertices_end] = boost::vertices(*graph);
    for (const auto &v : boost::make_iterator_range(vertices_begin, vertices_end)) {
        // Skip v1 and v2 which have explicit properties
        if ((*graph)[v].name == "vertex1" || (*graph)[v].name == "vertex2") {
            continue;
        }

        // This should be v3: named by its DOT node id, other properties default
        found_v3 = true;
        BOOST_CHECK_EQUAL((*graph)[v].name, "v3");
        BOOST_CHECK_EQUAL((*graph)[v].player, -1);
        BOOST_CHECK_EQUAL((*graph)[v].priority, -1);
        BOOST_TEST_MESSAGE("Found auto-created v3 with default values");
        break;
    }
    BOOST_CHECK(found_v3);
}

BOOST_AUTO_TEST_CASE(TestParseMissingPlayerAttribute) {
    // Vertex v2 is missing the required "player" attribute
    std::string dot_content = R"(
digraph TestGraph {
    v1 [name="vertex1", player=0, priority=2];
    v2 [name="vertex2", priority=3];
    v1 -> v2 [label="edge1"];
}
)";

    std::istringstream input(dot_content);

    // Parse the graph (will succeed with sentinel value for missing player)
    auto graph = test_graph::parse_dot(input);
    BOOST_REQUIRE(graph != nullptr);

    // Find v2 and check if player has sentinel value -1 (indicating it wasn't set)
    bool found_v2 = false;
    const auto [vertices_begin, vertices_end] = boost::vertices(*graph);
    for (const auto &v : boost::make_iterator_range(vertices_begin, vertices_end)) {
        if ((*graph)[v].name == "vertex2") {
            found_v2 = true;
            // Player should be -1 (sentinel) since it wasn't set in DOT
            BOOST_CHECK_EQUAL((*graph)[v].player, -1);
            BOOST_TEST_MESSAGE("v2 player value (sentinel for missing): " + std::to_string((*graph)[v].player));
        }
    }
    BOOST_CHECK(found_v2);
}

BOOST_AUTO_TEST_CASE(TestParseInvalidDOTSyntax) {
    // Completely malformed DOT content - not even close to valid
    std::string dot_content = "This is not DOT format at all!";

    std::istringstream input(dot_content);

    // Should throw ParseError due to completely invalid format
    BOOST_CHECK_THROW(test_graph::parse_dot(input), ggg::graphs::ParseError);
}

BOOST_AUTO_TEST_CASE(TestParseEmptyGraph) {
    std::string dot_content = R"(
digraph TestGraph {
}
)";

    std::istringstream input(dot_content);
    auto graph = test_graph::parse_dot(input);

    BOOST_REQUIRE(graph != nullptr);
    BOOST_CHECK_EQUAL(boost::num_vertices(*graph), 0);
    BOOST_CHECK_EQUAL(boost::num_edges(*graph), 0);
}

BOOST_AUTO_TEST_CASE(TestParseGraphWithSelfLoop) {
    std::string dot_content = R"(
digraph TestGraph {
    v1 [name="vertex1", player=0, priority=2];
    v1 -> v1 [label="self_loop"];
}
)";

    std::istringstream input(dot_content);
    auto graph = test_graph::parse_dot(input);

    BOOST_REQUIRE(graph != nullptr);
    BOOST_CHECK_EQUAL(boost::num_vertices(*graph), 1);
    BOOST_CHECK_EQUAL(boost::num_edges(*graph), 1);
}

BOOST_AUTO_TEST_CASE(TestParseMalformedLineWithEdgeReference) {
    // This tests Boost GraphViz parser behavior with malformed syntax
    // The line "asdfasdasdasd //v4 [player=0, priority=0];" is invalid
    // Boost's parser is lenient and does NOT throw exceptions for syntax errors
    // It ignores malformed lines and may auto-create vertices with default values for attributes
    //
    // IMPORTANT: This is a known limitation of Boost's GraphViz parser.
    // To catch malformed DOT files, use validators that check for:
    // - Empty vertex names
    // - Sentinel values (-1) in required fields
    // - Out-degree constraints
    std::string dot_content = R"(
digraph TestGraph {
    v0 [name="v0", player=1, priority=0];
    asdfasdasdasd //v4 [player=0, priority=0];
    v0->v4  [label="edge_to_undefined"];
}
)";

    std::istringstream input(dot_content);

    // Boost's parser won't throw - it creates vertices with sentinel defaults
    auto graph = test_graph::parse_dot(input);
    BOOST_REQUIRE(graph != nullptr);

    // Boost creates:
    // - An unnamed vertex (from malformed line)
    // - v0 (properly defined)
    // - Another unnamed vertex (auto-created v4 referenced by edge)
    BOOST_TEST_MESSAGE("Number of vertices: " + std::to_string(boost::num_vertices(*graph)));
    {
        const auto [v_begin, v_end] = boost::vertices(*graph);
        for (auto v : boost::make_iterator_range(v_begin, v_end)) {
            BOOST_TEST_MESSAGE("Vertex: name='" + (*graph)[v].name +
                               "', player=" + std::to_string((*graph)[v].player) +
                               ", priority=" + std::to_string((*graph)[v].priority));
        }
    }

    BOOST_CHECK_EQUAL(boost::num_edges(*graph), 1);

    // Multiple vertices will have sentinel values due to malformed input
    int vertices_with_sentinels = 0;
    {
        const auto [vb, ve] = boost::vertices(*graph);
        for (auto v : boost::make_iterator_range(vb, ve)) {
            if ((*graph)[v].player == -1 && (*graph)[v].priority == -1) {
                vertices_with_sentinels++;
            }
        }
    }
    // Expect 2 vertices with sentinel values (from malformed line and auto-created v4)
    BOOST_CHECK_EQUAL(vertices_with_sentinels, 2);
}

BOOST_AUTO_TEST_SUITE_END()
