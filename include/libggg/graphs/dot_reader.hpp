#pragma once

#include <cstddef>
#include <stdexcept>
#include <string>
#include <string_view>
#include <unordered_map>
#include <utility>
#include <vector>

namespace ggg {
namespace graphs {
namespace detail {

/**
 * @brief A directed graph as read from DOT text: node ids, attributes and edges, before any typing
 *
 * Attributes are (name, value) pairs in the order they were given: the last one with a name is its value. A node's
 * attributes start with the node defaults in force where it was first mentioned, an edge's with the edge defaults.
 */
struct DotGraph {
    using Attributes = std::vector<std::pair<std::string, std::string>>;
    struct Edge {
        std::size_t source;
        std::size_t target;
        Attributes attributes;
    };
    std::vector<std::string> node_ids;       ///< in order of first mention
    std::vector<Attributes> node_attributes; ///< per node, indexed like node_ids
    std::vector<Edge> edges;                 ///< in file order, one per arrow of each edge statement
    Attributes graph_attributes;
};

/**
 * @brief Reads one directed graph in the subset of the DOT language that game files use
 *
 * Accepted: `digraph [id] { ... }` with node statements `a [k=v, ...]`, edge statements `a -> b -> c [k=v, ...]`,
 * graph attributes `graph [...]` and `k = v`, identifiers, numerals (no exponent), quoted strings (a backslash before
 * `"` or a line feed escapes it, `+` joins quoted strings), attributes without a value (`"true"`), and comments
 * (`//`, block comments, and lines starting with `#`). On this subset the result is the one Boost's read_graphviz()
 * gave. Everything else, including undirected and strict graphs, node and edge defaults (`node [...]`,
 * `edge [...]`), subgraphs, ports, HTML strings and characters outside these tokens, is an error.
 *
 * Time O(length of the text), plus one hash lookup per node mention.
 */
class DotReader {
  public:
    explicit DotReader(std::string_view text) : text_(text) {}

    /// @throws std::runtime_error naming the line of the first unsupported or malformed input.
    DotGraph read() {
        Token token = next();
        if (token.is_keyword("strict")) {
            fail("strict graphs are not supported");
        }
        if (token.is_keyword("graph")) {
            fail("tried to read an undirected graph into a directed graph");
        }
        if (!token.is_keyword("digraph")) {
            fail("wanted \"digraph\"");
        }
        token = next();
        if (token.kind == Kind::Id) {
            token = next(); // the graph's name
        }
        expect(token, Kind::LeftBrace, "wanted \"{\"");
        while (true) {
            token = next();
            if (token.kind == Kind::RightBrace) {
                break;
            }
            statement(std::move(token));
            if (peek().kind == Kind::Semicolon) {
                next();
            }
        }
        if (next().kind != Kind::End) {
            fail("wanted the end of the input after \"}\"");
        }
        return std::move(graph_);
    }

  private:
    enum class Kind { Id,
                      Keyword,
                      LeftBrace,
                      RightBrace,
                      LeftBracket,
                      RightBracket,
                      Semicolon,
                      Comma,
                      Equals,
                      Arrow,
                      End };

    struct Token {
        Kind kind = Kind::End;
        std::string text; // an id's value, or a keyword in lower case

        bool is_keyword(std::string_view keyword) const { return kind == Kind::Keyword && text == keyword; }
    };

    std::string_view text_;
    std::size_t pos_ = 0;
    std::size_t line_ = 1;
    bool peeked_ = false;
    Token lookahead_;
    DotGraph graph_;
    std::unordered_map<std::string, std::size_t> index_;

    [[noreturn]] void fail(const std::string &message) const {
        throw std::runtime_error("line " + std::to_string(line_) + ": " + message);
    }

    void expect(const Token &token, Kind kind, const char *message) const {
        if (token.kind != kind) {
            fail(message);
        }
    }

    // --- Tokens ---

    char at(std::size_t i) const { return i < text_.size() ? text_[i] : '\0'; }
    static bool is_digit(char c) { return c >= '0' && c <= '9'; }
    static bool is_id_start(char c) { return (c >= 'a' && c <= 'z') || (c >= 'A' && c <= 'Z') || c == '_'; }
    static bool is_line_end(char c) { return c == '\n' || c == '\r' || c == '\f'; }

    void skip_space_and_comments() {
        while (pos_ < text_.size()) {
            const char c = text_[pos_];
            if (c == '\n') {
                ++line_;
                ++pos_;
            } else if (c == ' ' || c == '\t' || c == '\r' || c == '\f' || c == '\v') {
                ++pos_;
            } else if ((c == '/' && at(pos_ + 1) == '/') || (c == '#' && (pos_ == 0 || is_line_end(text_[pos_ - 1])))) {
                // A // comment, or a '#' line (C preprocessor output in the DOT language). Boost's reader takes a
                // carriage return or form feed as a line end too.
                while (pos_ < text_.size() && !is_line_end(text_[pos_])) {
                    ++pos_;
                }
            } else if (c == '/' && at(pos_ + 1) == '*') {
                const std::size_t end = text_.find("*/", pos_ + 2);
                if (end == std::string_view::npos) {
                    fail("unterminated comment");
                }
                for (std::size_t i = pos_; i < end; ++i) {
                    line_ += text_[i] == '\n' ? 1 : 0;
                }
                pos_ = end + 2;
            } else {
                return;
            }
        }
    }

    const Token &peek() {
        if (!peeked_) {
            lookahead_ = scan();
            peeked_ = true;
        }
        return lookahead_;
    }

    Token next() {
        if (peeked_) {
            peeked_ = false;
            return std::move(lookahead_);
        }
        return scan();
    }

    Token scan() {
        skip_space_and_comments();
        if (pos_ >= text_.size()) {
            return {Kind::End, {}};
        }
        const char c = text_[pos_];
        switch (c) {
        case '{':
            ++pos_;
            return {Kind::LeftBrace, {}};
        case '}':
            ++pos_;
            return {Kind::RightBrace, {}};
        case '[':
            ++pos_;
            return {Kind::LeftBracket, {}};
        case ']':
            ++pos_;
            return {Kind::RightBracket, {}};
        case ';':
            ++pos_;
            return {Kind::Semicolon, {}};
        case ',':
            ++pos_;
            return {Kind::Comma, {}};
        case '=':
            ++pos_;
            return {Kind::Equals, {}};
        case '"':
            return {Kind::Id, quoted()};
        case ':':
            fail("ports are not supported");
        case '<':
            fail("HTML strings are not supported");
        default:
            break;
        }
        if (c == '-' && at(pos_ + 1) == '>') {
            pos_ += 2;
            return {Kind::Arrow, {}};
        }
        if (c == '-' && at(pos_ + 1) == '-') {
            fail("\"--\" in a directed graph");
        }
        if (c == '-' || c == '.' || is_digit(c)) {
            return {Kind::Id, numeral()};
        }
        if (is_id_start(c)) {
            const std::size_t start = pos_;
            while (is_id_start(at(pos_)) || is_digit(at(pos_))) {
                ++pos_;
            }
            std::string word(text_.substr(start, pos_ - start));
            std::string lower = word;
            for (char &ch : lower) {
                ch = (ch >= 'A' && ch <= 'Z') ? static_cast<char>(ch - 'A' + 'a') : ch;
            }
            for (const char *keyword : {"node", "edge", "graph", "digraph", "subgraph", "strict"}) {
                if (lower == keyword) {
                    return {Kind::Keyword, lower};
                }
            }
            return {Kind::Id, word};
        }
        fail(std::string("invalid character '") + c + "'");
    }

    // -?(\.[0-9]+|[0-9]+(\.[0-9]*)?), as in the DOT grammar: no exponent.
    std::string numeral() {
        const std::size_t start = pos_;
        if (at(pos_) == '-') {
            ++pos_;
        }
        if (at(pos_) == '.') {
            ++pos_;
            if (!is_digit(at(pos_))) {
                fail("invalid numeral");
            }
            while (is_digit(at(pos_))) {
                ++pos_;
            }
        } else {
            if (!is_digit(at(pos_))) {
                fail("invalid numeral");
            }
            while (is_digit(at(pos_))) {
                ++pos_;
            }
            if (at(pos_) == '.') {
                ++pos_;
                while (is_digit(at(pos_))) {
                    ++pos_;
                }
            }
        }
        return std::string(text_.substr(start, pos_ - start));
    }

    // A quoted string, and any quoted strings joined to it with '+'. A backslash keeps the next character inside the
    // string; then, as in Boost's reader, a backslash before '"' is dropped, one before a line feed is dropped with
    // it, and any other stays (so "a\\b" keeps both backslashes).
    std::string quoted() {
        std::string value;
        while (true) {
            const std::size_t start = ++pos_; // after the opening quote
            while (true) {
                if (pos_ >= text_.size()) {
                    fail("unterminated string");
                }
                const char c = text_[pos_];
                if (c == '"') {
                    break;
                }
                line_ += c == '\n' ? 1 : 0;
                if (c == '\\' && pos_ + 1 < text_.size()) {
                    line_ += text_[pos_ + 1] == '\n' ? 1 : 0;
                    pos_ += 2;
                } else {
                    ++pos_;
                }
            }
            const std::string_view raw = text_.substr(start, pos_ - start);
            ++pos_; // the closing quote
            for (std::size_t i = 0; i < raw.size(); ++i) {
                if (raw[i] == '\\' && i + 1 < raw.size() && raw[i + 1] == '"') {
                    value += '"';
                    ++i;
                } else if (raw[i] == '\\' && i + 1 < raw.size() && raw[i + 1] == '\n') {
                    ++i;
                } else {
                    value += raw[i];
                }
            }
            const std::size_t after = pos_;
            const std::size_t line = line_;
            skip_space_and_comments();
            if (at(pos_) == '+') {
                ++pos_;
                skip_space_and_comments();
                if (at(pos_) != '"') {
                    fail("wanted a quoted string after '+'");
                }
                continue;
            }
            // No '+': rewind, so that an error on the next token reports that token's own line.
            pos_ = after;
            line_ = line;
            return value;
        }
    }

    // --- Grammar ---

    std::size_t node(const Token &token) {
        const auto [it, added] = index_.try_emplace(token.text, graph_.node_ids.size());
        if (added) {
            graph_.node_ids.push_back(token.text);
            graph_.node_attributes.emplace_back();
        }
        return it->second;
    }

    // Zero or more [a=b, ...] lists.
    void attribute_lists(DotGraph::Attributes &attributes) {
        while (peek().kind == Kind::LeftBracket) {
            next();
            while (true) {
                Token name = next();
                if (name.kind == Kind::RightBracket) {
                    break;
                }
                expect(name, Kind::Id, "wanted an attribute name");
                std::string value = "true";
                if (peek().kind == Kind::Equals) {
                    next();
                    Token token = next();
                    expect(token, Kind::Id, "wanted a value after '='");
                    value = std::move(token.text);
                }
                attributes.emplace_back(std::move(name.text), std::move(value));
                if (peek().kind == Kind::Semicolon || peek().kind == Kind::Comma) {
                    next();
                }
            }
        }
    }

    void statement(Token token) {
        if (token.is_keyword("graph")) {
            if (peek().kind != Kind::LeftBracket) {
                fail("wanted \"[\" after \"graph\"");
            }
            attribute_lists(graph_.graph_attributes);
        } else if (token.is_keyword("node") || token.is_keyword("edge")) {
            fail("node and edge defaults are not supported");
        } else if (token.is_keyword("subgraph") || token.kind == Kind::LeftBrace) {
            fail("subgraphs are not supported");
        } else if (token.kind == Kind::Id && peek().kind == Kind::Equals) {
            next();
            Token value = next();
            expect(value, Kind::Id, "wanted a value after '='");
            graph_.graph_attributes.emplace_back(std::move(token.text), std::move(value.text));
        } else if (token.kind == Kind::Id) {
            std::vector<std::size_t> nodes{node(token)};
            while (peek().kind == Kind::Arrow) {
                next();
                Token target = next();
                if (target.is_keyword("subgraph") || target.kind == Kind::LeftBrace) {
                    fail("subgraphs are not supported");
                }
                expect(target, Kind::Id, "wanted a node after \"->\"");
                nodes.push_back(node(target));
            }
            if (nodes.size() == 1) {
                attribute_lists(graph_.node_attributes[nodes.front()]);
                return;
            }
            DotGraph::Attributes attributes;
            attribute_lists(attributes);
            for (std::size_t i = 0; i + 1 < nodes.size(); ++i) {
                graph_.edges.push_back({nodes[i], nodes[i + 1], attributes});
            }
        } else {
            fail("invalid start of a statement");
        }
    }
};

/// Read one directed graph in the subset of DOT that game files use (see DotReader).
inline DotGraph read_dot(std::string_view text) { return DotReader(text).read(); }

} // namespace detail
} // namespace graphs
} // namespace ggg
