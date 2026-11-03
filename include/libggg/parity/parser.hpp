#pragma once
#include "libggg/parity/graph.hpp"
#include <algorithm>
#include <cctype>
#include <charconv>
#include <fstream>
#include <iterator>
#include <limits>
#include <memory>
#include <sstream>
#include <stdexcept>
#include <string>
#include <string_view>
#include <system_error>
#include <unordered_map>
#include <unordered_set>
#include <vector>

namespace ggg {
namespace parity {
namespace graph {

namespace detail {

// Cursor over PGSolver text; tracks the line number for error messages.
struct PGScanner {
    std::string_view s;
    std::size_t line = 1;

    [[noreturn]] void fail(const std::string &msg) const {
        throw graphs::ParseError("PGSolver parsing error, line " + std::to_string(line) + ": " + msg);
    }

    // Skip whitespace and `#` comments.
    void skip() {
        while (!s.empty()) {
            if (s.front() == '\n') {
                ++line;
            } else if (s.front() == '#') {
                s.remove_prefix(std::min(s.find('\n'), s.size()));
                continue;
            } else if (!std::isspace(static_cast<unsigned char>(s.front()))) {
                return;
            }
            s.remove_prefix(1);
        }
    }

    bool at_end() {
        skip();
        return s.empty();
    }

    bool peek(char c) {
        skip();
        return !s.empty() && s.front() == c;
    }

    void expect(char c) {
        if (!peek(c)) {
            fail(std::string("expected '") + c + "'");
        }
        s.remove_prefix(1);
    }

    // Consume the keyword `kw` if it is the next token.
    bool keyword(std::string_view kw) {
        skip();
        if (!s.starts_with(kw) || (s.size() > kw.size() && std::isalnum(static_cast<unsigned char>(s[kw.size()])))) {
            return false;
        }
        s.remove_prefix(kw.size());
        return true;
    }

    // Read a non-negative integer that is at most `max`.
    long long number(const char *what, long long max = std::numeric_limits<int>::max()) {
        skip();
        long long value = 0;
        const auto [end, ec] = std::from_chars(s.data(), s.data() + s.size(), value);
        if (ec != std::errc{} || value < 0 || value > max) {
            fail(std::string("expected integer in range for ") + what);
        }
        s.remove_prefix(static_cast<std::size_t>(end - s.data()));
        return value;
    }

    // Read a quoted name (at the opening quote); `\"` and `\\` are escapes.
    std::string name() {
        std::string result;
        s.remove_prefix(1);
        while (!s.empty()) {
            const char c = s.front();
            s.remove_prefix(1);
            if (c == '"') {
                return result;
            }
            if (c == '\\' && !s.empty() && (s.front() == '"' || s.front() == '\\')) {
                result += s.front();
                s.remove_prefix(1);
            } else {
                if (c == '\n') {
                    ++line;
                }
                result += c;
            }
        }
        fail("unterminated vertex name");
    }
};

// The text after leading whitespace and comments (`//`, block comments, `#` lines).
inline std::string_view skip_comments(std::string_view s) {
    while (true) {
        while (!s.empty() && std::isspace(static_cast<unsigned char>(s.front()))) {
            s.remove_prefix(1);
        }
        if (s.starts_with("//") || s.starts_with('#')) {
            s.remove_prefix(std::min(s.find('\n'), s.size()));
        } else if (s.starts_with("/*")) {
            const auto end = s.find("*/", 2);
            s.remove_prefix(end == std::string_view::npos ? s.size() : end + 2);
        } else {
            return s;
        }
    }
}

} // namespace detail

/**
 * @brief Parse a parity game in PGSolver format (as used by PGSolver, Oink and standard benchmark suites)
 *
 * Optional `parity <max_id>;` and `start <id>;`, then one vertex spec per vertex:
 * `<id> <priority> <owner> <succ>,<succ>,... ["<name>"];`. The format is token-based, so specs may
 * share or span lines. Ids are non-negative and may be sparse; `#` starts a comment up to the end of
 * the line. A vertex is named by its quoted name if no other vertex has that name or id, else by its id.
 * The `start` line is ignored.
 * @throws ggg::graphs::ParseError with the line number on malformed or empty input
 *
 * Time and space: linear in the size of the input.
 */
inline std::shared_ptr<Graph> parse_pgsolver(std::istream &in) {
    const std::string text{std::istreambuf_iterator<char>(in), std::istreambuf_iterator<char>()};
    detail::PGScanner sc{text};
    auto g = std::make_shared<Graph>();
    std::unordered_map<long long, Vertex> vertex_of;
    std::vector<long long> ids;
    std::vector<std::string> given_names;
    struct PendingEdge {
        Vertex source;
        long long target;
        std::size_t line;
    };
    std::vector<PendingEdge> edges;
    constexpr long long max_number = std::numeric_limits<long long>::max();
    long long max_id = -1;

    while (!sc.at_end()) {
        if (sc.keyword("parity")) {
            max_id = sc.number("parity header", max_number);
            sc.expect(';');
            continue;
        }
        if (sc.keyword("start")) {
            sc.number("start vertex", max_number);
            sc.expect(';');
            continue;
        }

        const long long id = sc.number("vertex id", max_number);
        const long long priority = sc.number("priority");
        const long long owner = sc.number("owner");
        if (max_id >= 0 && id > max_id) {
            sc.fail("vertex id " + std::to_string(id) + " exceeds header maximum " + std::to_string(max_id));
        }
        if (vertex_of.contains(id)) {
            sc.fail("duplicate vertex id " + std::to_string(id));
        }
        const Vertex v = boost::add_vertex(*g);
        vertex_of.emplace(id, v);
        ids.push_back(id);
        (*g)[v].player = static_cast<int>(owner);
        (*g)[v].priority = static_cast<int>(priority);

        do {
            edges.push_back({v, sc.number("successor id", max_number), sc.line});
        } while (sc.peek(',') && (sc.expect(','), true));

        given_names.push_back(sc.peek('"') ? sc.name() : "");
        sc.expect(';');
    }
    if (ids.empty()) {
        throw graphs::ParseError("PGSolver parsing error: no vertices");
    }

    for (const auto &e : edges) {
        const auto it = vertex_of.find(e.target);
        if (it == vertex_of.end()) {
            throw graphs::ParseError("PGSolver parsing error, line " + std::to_string(e.line) + ": undeclared successor " + std::to_string(e.target));
        }
        boost::add_edge(e.source, it->second, *g);
    }

    // Every id is reserved as a name; a quoted name is used only if no other vertex claims it.
    std::unordered_map<std::string, int> claims;
    for (std::size_t i = 0; i < ids.size(); ++i) {
        ++claims[std::to_string(ids[i])];
        if (given_names[i] != std::to_string(ids[i])) {
            ++claims[given_names[i]];
        }
    }
    for (std::size_t i = 0; i < ids.size(); ++i) {
        const bool unique = !given_names[i].empty() && (given_names[i] == std::to_string(ids[i]) || claims[given_names[i]] == 1);
        (*g)[vertex_of[ids[i]]].name = unique ? given_names[i] : std::to_string(ids[i]);
    }
    return g;
}

/**
 * @brief Parse a parity game from DOT or PGSolver format, chosen by content
 *
 * The input is DOT if its first token, after whitespace and comments (`//`, block comments, `#` lines),
 * is `digraph`, `graph` or `strict` (matched case-insensitively); otherwise it is PGSolver.
 */
inline std::shared_ptr<Graph> parse(std::istream &in) {
    const std::string text{std::istreambuf_iterator<char>(in), std::istreambuf_iterator<char>()};
    const std::string_view s = detail::skip_comments(text);
    const auto has_dot_keyword = [&s](std::string_view w) {
        return s.size() >= w.size() && std::equal(w.begin(), w.end(), s.begin(), [](char a, char b) { return a == std::tolower(static_cast<unsigned char>(b)); });
    };
    std::istringstream is(text);
    if (has_dot_keyword("digraph") || has_dot_keyword("graph") || has_dot_keyword("strict")) {
        return parse_dot(is);
    }
    return parse_pgsolver(is);
}

/** @brief Open `fn` and forward to parse(std::istream&). */
inline std::shared_ptr<Graph> parse(const std::string &fn) {
    std::ifstream file(fn);
    if (!file.is_open()) {
        throw std::ios_base::failure(std::string("Failed to open file: ") + fn);
    }
    return parse(file);
}

} // namespace graph
} // namespace parity
} // namespace ggg
