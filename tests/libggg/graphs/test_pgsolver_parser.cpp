#include "libggg/parity/parser.hpp"
#include <boost/test/unit_test.hpp>
#include <sstream>

using namespace ggg::parity::graph;

namespace {
std::shared_ptr<Graph> pg(const std::string &text) {
    std::istringstream in(text);
    return parse_pgsolver(in);
}

std::shared_ptr<Graph> any(const std::string &text) {
    std::istringstream in(text);
    return parse(in);
}
} // namespace

BOOST_AUTO_TEST_SUITE(PGSolverParserTests)

BOOST_AUTO_TEST_CASE(BasicGame) {
    auto g = pg("0 3 0 1,2;\n1 2 1 0;\n2 0 0 2;\n");
    BOOST_REQUIRE_EQUAL(boost::num_vertices(*g), 3);
    BOOST_CHECK_EQUAL(boost::num_edges(*g), 4);
    BOOST_CHECK_EQUAL((*g)[0].priority, 3);
    BOOST_CHECK_EQUAL((*g)[0].player, 0);
    BOOST_CHECK_EQUAL((*g)[1].player, 1);
    BOOST_CHECK_EQUAL((*g)[1].name, "1");
}

BOOST_AUTO_TEST_CASE(HeaderStartCommentsAndCRLF) {
    auto g = pg("parity 1;\r\nstart 0;\r\n# comment\r\n\r\n0 1 0 1;\r\n1 2 1 0 ;\r\n");
    BOOST_CHECK_EQUAL(boost::num_vertices(*g), 2);
    BOOST_CHECK_EQUAL(boost::num_edges(*g), 2);
}

BOOST_AUTO_TEST_CASE(Names) {
    auto g = pg("0 1 0 1 \"a \\\"q\\\"\";\n1 2 1 0 \"a \\\"q\\\"\";\n2 0 0 2 \"x\";\n");
    BOOST_CHECK_EQUAL((*g)[0].name, "0"); // duplicated names fall back to ids
    BOOST_CHECK_EQUAL((*g)[1].name, "1");
    BOOST_CHECK_EQUAL((*g)[2].name, "x");
    g = pg("0 1 0 0 \"a \\\"q\\\" \\\\\";");
    BOOST_CHECK_EQUAL((*g)[0].name, "a \"q\" \\"); // escapes are resolved
}

BOOST_AUTO_TEST_CASE(SparseIdsAndForwardEdges) {
    auto g = pg("parity 100;\n100 1 0 7;\n7 2 1 100,7;\n");
    BOOST_REQUIRE_EQUAL(boost::num_vertices(*g), 2);
    BOOST_CHECK_EQUAL((*g)[0].name, "100");
    BOOST_CHECK_EQUAL((*g)[1].name, "7");
    BOOST_CHECK_EQUAL(boost::num_edges(*g), 3);
    BOOST_CHECK(boost::edge(0, 1, *g).second);
}

BOOST_AUTO_TEST_CASE(MalformedInput) {
    using ggg::graphs::ParseError;
    BOOST_CHECK_THROW(pg("0 1 0 1;\n1 2 1 5;\n"), ParseError);  // undeclared successor
    BOOST_CHECK_THROW(pg("0 1 0 0;\n0 1 0 0;\n"), ParseError);  // duplicate id
    BOOST_CHECK_THROW(pg("0 1 0 0\n"), ParseError);             // missing ';'
    BOOST_CHECK_THROW(pg("0 1 0;\n"), ParseError);              // no successors
    BOOST_CHECK_THROW(pg("0 x 0 0;\n"), ParseError);            // bad priority
    BOOST_CHECK_THROW(pg("0 1 0 0 \"abc;\n"), ParseError);      // unterminated name
    BOOST_CHECK_THROW(pg("parity 0;\n1 1 0 1;\n"), ParseError); // id above header
    BOOST_CHECK_THROW(pg("0 1 0 0,;\n"), ParseError);           // empty successor
    BOOST_CHECK_THROW(pg("0 -1 0 0;\n"), ParseError);           // negative priority
    try {
        pg("0 1 0 0;\n\n1 1 0 q;\n");
        BOOST_FAIL("expected ParseError");
    } catch (const ParseError &e) {
        BOOST_CHECK(std::string(e.what()).find("line 3") != std::string::npos);
    }
}

BOOST_AUTO_TEST_CASE(TokenBasedSpecs) {
    using ggg::graphs::ParseError;
    auto g = pg("0 1 0 1; 1 2 1\n 0\n \"b\"; # trailing comment\n");
    BOOST_CHECK_EQUAL(boost::num_vertices(*g), 2);
    BOOST_CHECK_EQUAL((*g)[1].name, "b");
    BOOST_CHECK_THROW(pg("0 1 0 0; garbage"), ParseError);
    BOOST_CHECK_THROW(pg("0 1 0 0; 1 2 1"), ParseError);
    BOOST_CHECK_THROW(pg("parity 1\n0 1 0 0;"), ParseError);
    BOOST_CHECK_THROW(pg("start 0\n0 1 0 0;"), ParseError);
}

BOOST_AUTO_TEST_CASE(NumbersOutOfRange) {
    using ggg::graphs::ParseError;
    BOOST_CHECK_THROW(pg("0 4294967296 0 0;"), ParseError);
    BOOST_CHECK_THROW(pg("0 1 4294967296 0;"), ParseError);
    BOOST_CHECK_THROW(pg("0 1 0 99999999999999999999;"), ParseError);
}

BOOST_AUTO_TEST_CASE(NameCollidesWithId) {
    auto g = pg("0 1 0 1 \"1\"; 1 2 1 0;");
    BOOST_CHECK_EQUAL((*g)[0].name, "0");
    BOOST_CHECK_EQUAL((*g)[1].name, "1");
    g = pg("5 1 0 5 \"5\";");
    BOOST_CHECK_EQUAL((*g)[0].name, "5");
}

BOOST_AUTO_TEST_CASE(EmptyInput) {
    using ggg::graphs::ParseError;
    BOOST_CHECK_THROW(pg(""), ParseError);
    BOOST_CHECK_THROW(pg("  \n# only a comment\n"), ParseError);
    BOOST_CHECK_THROW(pg("parity 3;"), ParseError);
    BOOST_CHECK_THROW(any(""), ParseError);
}

BOOST_AUTO_TEST_CASE(FormatDetection) {
    BOOST_CHECK_EQUAL(boost::num_vertices(*any("parity 1;\n0 1 0 1;\n1 0 1 0;\n")), 2);
    BOOST_CHECK_EQUAL(boost::num_vertices(*any("// c\n/* block */\n# hash\n  DiGraph g { a [player=0, priority=1]; a -> a; }")), 1);
    // strict graphs are detected as DOT, whose reader rejects them
    BOOST_CHECK_EXCEPTION(any("strict digraph { a -> b; }"), ggg::graphs::ParseError, [](const ggg::graphs::ParseError &e) {
        return std::string(e.what()).find("strict graphs are not supported") != std::string::npos;
    });
    BOOST_CHECK_EQUAL(boost::num_vertices(*any("# pg comment\n0 1 0 0;\n")), 1);
}

BOOST_AUTO_TEST_SUITE_END()
