#pragma once

#include "libggg/graphs/graph_utilities.hpp"
#include "libggg/graphs/validator.hpp"
#include <algorithm>
#include <charconv>
#include <cstddef>
#include <cstdint>
#include <fstream>
#include <functional>
#include <ios>
#include <istream>
#include <map>
#include <memory>
#include <optional>
#include <sstream>
#include <string>
#include <string_view>
#include <unordered_map>
#include <utility>
#include <vector>

namespace ggg {
namespace parity {
namespace hoa {

/**
 * @brief A deterministic parity automaton with controllable atomic propositions (SYNTCOMP's extended HOA)
 *
 * The game it specifies (SYNTCOMP parity track): from the current state,
 * the environment picks a value for each uncontrollable AP, then the
 * controller one for each controllable AP, and the automaton takes the edge
 * whose label holds. The controller (player 0) wins if the run is accepting.
 */
struct Automaton {
    /// A node of a label (Boolean formula over AP indices); nodes refer to their operands by index into `nodes`.
    struct Node {
        enum class Op { True,
                        False,
                        Ap,
                        Not,
                        And,
                        Or } op;
        unsigned ap = 0;                 ///< Op::Ap: the AP index.
        std::size_t left = 0, right = 0; ///< Operands: Not uses left; And and Or both.
    };
    static constexpr std::size_t NoLabel = SIZE_MAX;

    struct Edge {
        std::size_t label; ///< Root node, or NoLabel (implicit label).
        unsigned target;
        std::vector<unsigned> marks; ///< Acceptance sets of the edge.
    };
    struct State {
        bool defined = false;
        std::size_t label = NoLabel; ///< State label: the label of all its edges.
        std::vector<unsigned> marks; ///< State-based acceptance sets: those of all its edges.
        std::vector<Edge> edges;
    };

    unsigned num_aps = 0;
    std::vector<bool> controllable; ///< Per AP.
    std::vector<unsigned> start;    ///< The states of each Start: line (one each; conjunctions are rejected).
    unsigned num_sets = 0;          ///< Number of acceptance sets of the Acceptance: line.
    std::string acceptance;         ///< The acceptance condition, its tokens concatenated without spaces.
    std::vector<State> states;      ///< Size States:.
    std::vector<Node> nodes;        ///< The nodes of all labels and aliases; labels share nodes (equal texts, literals).
};

/// A parity condition (HOA `parity max|min even|odd k`): whether the largest or smallest set seen infinitely often decides, and whether it must be even.
struct Parity {
    bool max;
    bool even;
};

/**
 * @brief The parity condition that @p automaton's Acceptance formula is, if it is one in HOA's canonical form
 *
 * For k sets in order of decreasing weight c_1, ..., c_k (max: k-1 down to 0, min: 0 up to k-1) the canonical
 * formula is X(c_1) op (X(c_2) op (... X(c_k))), where X(c) op is `Inf(c) |` if c is good (has the winning
 * parity) and `Fin(c) &` if not; k = 0 is `t` (odd) or `f` (even). acc-name is ignored, so `Buchi` (Inf(0)),
 * `co-Buchi` and `Rabin 1` are recognised too. O(length of the formula).
 */
inline std::optional<Parity> parity_condition(const Automaton &automaton) {
    const std::size_t k = automaton.num_sets;
    if (k > automaton.acceptance.size()) { // each set takes at least 6 characters
        return std::nullopt;
    }
    for (const bool max : {true, false}) {
        for (const bool even : {true, false}) {
            const auto good = [&](std::size_t c) { return (c % 2 == 0) == even; };
            std::string formula = k == 0 ? (even ? "f" : "t") : "";
            for (std::size_t i = 0; i < k; ++i) {
                const std::size_t c = max ? k - 1 - i : i;
                formula += (good(c) ? "Inf(" : "Fin(") + std::to_string(c) + ")";
                if (i + 1 < k) {
                    formula += good(c) ? "|" : "&";
                    formula += i + 2 < k ? "(" : "";
                }
            }
            formula.append(k > 2 ? k - 2 : 0, ')');
            if (formula == automaton.acceptance) {
                return Parity{max, even};
            }
        }
    }
    return std::nullopt;
}

/**
 * @brief The priority, in GGG's convention (max priority seen infinitely often, even: player 0 wins), of an edge with acceptance sets @p marks
 *
 * The edge's deciding set c is its largest (max) or smallest (min) mark; an
 * edge without marks counts as the virtual set -1 (max) or k (min), which
 * is how HOA's canonical formulas judge a run that sees no set infinitely
 * often. c is mapped to c + 1 (max) or k - c (min), order-preserving onto
 * 0 .. k + 1, plus 1 if needed so that the priority is even exactly when c
 * is good. O(|marks|).
 */
inline int priority(const Parity &parity, unsigned num_sets, const std::vector<unsigned> &marks) {
    const auto k = static_cast<long long>(num_sets);
    long long c = parity.max ? -1 : k;
    for (const unsigned mark : marks) {
        c = parity.max ? std::max<long long>(c, mark) : std::min<long long>(c, mark);
    }
    const long long ordered = parity.max ? c + 1 : k - c;
    const bool good = (((c % 2) + 2) % 2 == 0) == parity.even; // c may be -1, which is odd
    return static_cast<int>(ordered + ((ordered % 2 == 0) != good ? 1 : 0));
}

namespace detail {

// Tokens of HOA: header names ("name:"), integers, strings, identifiers, aliases (@name), punctuation and --BODY-- etc.
struct HoaReader {
    std::string_view s;
    std::size_t line = 1;
    enum class Kind { Header,
                      Int,
                      String,
                      Ident,
                      Alias,
                      Punct,
                      Section,
                      End } kind = Kind::End;
    std::string_view text; ///< Into the input, which outlives the reader.

    // The C locale's character classes, without the calls into the C library.
    static bool is_space(char c) { return c == ' ' || (c >= '\t' && c <= '\r'); }
    static bool is_digit(char c) { return c >= '0' && c <= '9'; }
    static bool is_alpha(char c) { return (c >= 'a' && c <= 'z') || (c >= 'A' && c <= 'Z'); }
    static bool is_word(char c) { return is_alpha(c) || is_digit(c) || c == '_' || c == '-'; }

    [[noreturn]] void fail(const std::string &msg) const {
        throw graphs::ParseError("HOA parsing error, line " + std::to_string(line) + ": " + msg);
    }

    void skip_space() {
        for (;;) {
            while (!s.empty() && is_space(s.front())) {
                line += s.front() == '\n' ? 1 : 0;
                s.remove_prefix(1);
            }
            if (!s.starts_with("/*")) {
                return;
            }
            int depth = 0; // HOA comments nest
            do {
                if (s.empty()) {
                    fail("unterminated comment");
                }
                if (s.starts_with("/*")) {
                    ++depth;
                    s.remove_prefix(2);
                } else if (s.starts_with("*/")) {
                    --depth;
                    s.remove_prefix(2);
                } else {
                    line += s.front() == '\n' ? 1 : 0;
                    s.remove_prefix(1);
                }
            } while (depth > 0);
        }
    }

    /// Read the next token into kind and text.
    void next() {
        skip_space();
        text = {};
        if (s.empty()) {
            kind = Kind::End;
            return;
        }
        const auto word = [&](std::size_t from) {
            std::size_t n = from;
            while (n < s.size() && is_word(s[n])) {
                ++n;
            }
            return n;
        };
        const char c = s.front();
        std::size_t n = 1;
        if (is_digit(c)) {
            kind = Kind::Int;
            n = word(0);
        } else if (is_alpha(c) || c == '_') {
            n = word(0);
            kind = n < s.size() && s[n] == ':' ? Kind::Header : Kind::Ident;
            n += kind == Kind::Header ? 1 : 0;
        } else if (c == '@') {
            kind = Kind::Alias;
            n = word(1);
        } else if (c == '"') {
            kind = Kind::String;
            while (n < s.size() && s[n] != '"') {
                n += s[n] == '\\' ? 2 : 1;
            }
            if (n >= s.size()) {
                fail("unterminated string");
            }
            ++n;
        } else if (s.starts_with("--")) {
            kind = Kind::Section;
            const auto end = s.find("--", 2);
            n = end == std::string_view::npos ? s.size() : end + 2;
        } else if (c == '[' || c == ']' || c == '{' || c == '}' || c == '(' || c == ')' || c == '&' || c == '|' ||
                   c == '!') {
            kind = Kind::Punct;
        } else {
            fail(std::string("unexpected character '") + c + "'");
        }
        text = s.substr(0, n);
        if (kind == Kind::String || kind == Kind::Section) { // the only tokens that can span lines
            line += static_cast<std::size_t>(std::count(text.begin(), text.end(), '\n'));
        }
        s.remove_prefix(n);
    }

    bool is(Kind k, std::string_view t = {}) const { return kind == k && (t.empty() || text == t); }
    /// Faster is(Kind::Punct, {c}), for the labels.
    bool is_punct(char c) const { return kind == Kind::Punct && text.front() == c; }

    void expect(Kind k, std::string_view t, const char *what) {
        if (!is(k, t)) {
            fail(std::string("expected ") + what + ", got '" + std::string(text) + "'");
        }
        next();
    }

    unsigned integer() {
        unsigned value = 0;
        const auto [end, error] = std::from_chars(text.data(), text.data() + text.size(), value);
        if (kind != Kind::Int || error != std::errc{} || end != text.data() + text.size()) {
            fail("expected a number, got '" + std::string(text) + "'");
        }
        next();
        return value;
    }
};

// Labels: or := and ('|' and)*, and := not ('&' not)*, not := '!' not | 't' | 'f' | INT | @alias | '(' or ')'.
struct LabelParser {
    HoaReader &reader;
    Automaton &automaton;
    const std::map<std::string, std::size_t, std::less<>> &aliases;

    std::vector<std::size_t> literals; ///< [2 ap + negated]: the node of the literal, made once (labels are mostly literals)

    std::size_t add(Automaton::Node node) {
        automaton.nodes.push_back(node);
        return automaton.nodes.size() - 1;
    }
    std::size_t literal(unsigned ap, bool negated) {
        literals.resize(std::max<std::size_t>(literals.size(), 2 * std::size_t{automaton.num_aps}), Automaton::NoLabel);
        auto &node = literals[(2 * ap) + (negated ? 1 : 0)];
        if (node == Automaton::NoLabel) {
            node = negated ? add({Automaton::Node::Op::Not, 0, literal(ap, false), 0}) : add({Automaton::Node::Op::Ap, ap});
        }
        return node;
    }
    std::size_t disjunction() {
        auto left = conjunction();
        while (reader.is_punct('|')) {
            reader.next();
            left = add({Automaton::Node::Op::Or, 0, left, conjunction()});
        }
        return left;
    }
    std::size_t conjunction() {
        auto left = negation();
        while (reader.is_punct('&')) {
            reader.next();
            left = add({Automaton::Node::Op::And, 0, left, negation()});
        }
        return left;
    }
    std::size_t negation() {
        using Op = Automaton::Node::Op;
        using Kind = HoaReader::Kind;
        if (reader.is_punct('!')) {
            reader.next();
            const auto inner = negation();
            const auto &node = automaton.nodes[inner];
            return node.op == Op::Ap ? literal(node.ap, true) : add({Op::Not, 0, inner, 0});
        }
        if (reader.is_punct('(')) {
            reader.next();
            const auto inner = disjunction();
            reader.expect(Kind::Punct, ")", "')'");
            return inner;
        }
        if (reader.is(Kind::Ident, "t") || reader.is(Kind::Ident, "f")) {
            const bool value = reader.text == "t";
            reader.next();
            return add({value ? Op::True : Op::False});
        }
        if (reader.is(Kind::Alias)) {
            const auto it = aliases.find(reader.text);
            if (it == aliases.end()) {
                reader.fail("undefined alias " + std::string(reader.text));
            }
            reader.next();
            return it->second;
        }
        const unsigned ap = reader.integer();
        if (ap >= automaton.num_aps) {
            reader.fail("AP " + std::to_string(ap) + " is not declared");
        }
        return literal(ap, false);
    }
};

} // namespace detail

/**
 * @brief Read an automaton in SYNTCOMP's extended HOA format (HOA v1 with the header controllable-AP:)
 *
 * Reads the headers HOA, States, Start, AP, controllable-AP, Alias and
 * Acceptance and skips the others (acc-name, properties, name, tool, ...);
 * then the body: states `State: [label]? n "name"? {marks}?` and their
 * edges `[label]? target {marks}?`, up to --END--. Comments are skipped.
 *
 * O(size of the input) time and space.
 *
 * @throws graphs::ParseError on malformed input: an unknown token, a missing
 *         header (HOA, States, AP, Acceptance), an undeclared AP, an
 *         undefined alias, a state or target beyond States, a state listed twice.
 * @throws graphs::GraphValidationError on syntax this solver does not support: universal branching (`&` in
 *         Start or in an edge's target).
 */
inline std::shared_ptr<Automaton> parse(std::istream &in) {
    using Kind = detail::HoaReader::Kind;
    std::ostringstream buffer;
    buffer << in.rdbuf(); // in bulk: much faster than an istreambuf_iterator
    const std::string input = std::move(buffer).str();
    detail::HoaReader reader{input};
    Automaton automaton;
    std::map<std::string, std::size_t, std::less<>> aliases;
    detail::LabelParser labels{reader, automaton, aliases};
    bool seen_states = false, seen_aps = false, seen_acceptance = false;
    std::vector<unsigned> controllable;
    const auto state_ref = [&](const char *where) {
        const unsigned state = reader.integer();
        if (reader.is(Kind::Punct, "&")) {
            throw graphs::GraphValidationError(std::string("HOA: universal branching (") + where + ") is not supported");
        }
        return state;
    };

    reader.next();
    if (!reader.is(Kind::Header, "HOA:")) {
        reader.fail("expected 'HOA: v1'");
    }
    reader.next();
    reader.expect(Kind::Ident, "v1", "'v1'");
    while (!reader.is(Kind::Section, "--BODY--")) {
        if (!reader.is(Kind::Header)) {
            reader.fail("expected a header item or --BODY--, got '" + std::string(reader.text) + "'");
        }
        const std::string_view header = reader.text;
        reader.next();
        if (header == "States:") {
            automaton.states.resize(reader.integer());
            seen_states = true;
        } else if (header == "Start:") {
            automaton.start.push_back(state_ref("in Start"));
        } else if (header == "AP:") {
            automaton.num_aps = reader.integer();
            for (unsigned i = 0; i < automaton.num_aps; ++i) {
                reader.expect(Kind::String, {}, "an AP name");
            }
            seen_aps = true;
        } else if (header == "controllable-AP:") {
            while (reader.is(Kind::Int)) {
                controllable.push_back(reader.integer());
            }
        } else if (header == "Alias:") {
            if (!reader.is(Kind::Alias)) {
                reader.fail("expected an alias name");
            }
            const std::string name(reader.text);
            reader.next();
            aliases[name] = labels.disjunction();
        } else if (header == "Acceptance:") {
            automaton.num_sets = reader.integer();
            while (reader.is(Kind::Ident) || reader.is(Kind::Int) || reader.is(Kind::Punct)) {
                automaton.acceptance += reader.text;
                reader.next();
            }
            seen_acceptance = true;
        } else {
            while (!reader.is(Kind::Header) && !reader.is(Kind::Section) && !reader.is(Kind::End)) {
                reader.next();
            }
        }
    }
    if (!seen_states || !seen_aps || !seen_acceptance) {
        reader.fail("the headers States, AP and Acceptance are required");
    }
    automaton.controllable.assign(automaton.num_aps, false);
    for (const unsigned ap : controllable) {
        if (ap >= automaton.num_aps) {
            reader.fail("controllable AP " + std::to_string(ap) + " is not declared");
        }
        automaton.controllable[ap] = true;
    }

    const auto check_state = [&](unsigned state) {
        if (state >= automaton.states.size()) {
            reader.fail("state " + std::to_string(state) + " is beyond States");
        }
        return state;
    };
    // Labels repeat (in SYNTCOMP's automata 2 to 10 times each), so each label text is parsed once. Texts with a '/'
    // are not cached: a comment may hide the ']' the text ends at.
    std::unordered_map<std::string_view, std::size_t> parsed_labels;
    const auto label = [&] {
        if (!reader.is(Kind::Punct, "[")) {
            return Automaton::NoLabel;
        }
        const auto end = reader.s.find(']');
        const auto text = reader.s.substr(0, end);
        const bool cacheable = end != std::string_view::npos && text.find('/') == std::string_view::npos;
        if (const auto it = cacheable ? parsed_labels.find(text) : parsed_labels.end(); it != parsed_labels.end()) {
            reader.line += static_cast<std::size_t>(std::count(text.begin(), text.end(), '\n'));
            reader.s.remove_prefix(end + 1);
            reader.next();
            return it->second;
        }
        reader.next();
        const auto root = labels.disjunction();
        reader.expect(Kind::Punct, "]", "']'");
        if (cacheable) {
            parsed_labels.emplace(text, root);
        }
        return root;
    };
    const auto marks = [&] {
        std::vector<unsigned> result;
        if (reader.is(Kind::Punct, "{")) {
            reader.next();
            while (reader.is(Kind::Int)) {
                result.push_back(reader.integer());
            }
            reader.expect(Kind::Punct, "}", "'}'");
        }
        return result;
    };
    reader.next();
    while (!reader.is(Kind::Section, "--END--")) {
        if (!reader.is(Kind::Header, "State:")) {
            reader.fail("expected 'State:' or --END--, got '" + std::string(reader.text) + "'");
        }
        reader.next();
        const auto state_label = label();
        auto &state = automaton.states[check_state(reader.integer())];
        if (state.defined) {
            reader.fail("state listed twice");
        }
        state.defined = true;
        state.label = state_label;
        if (reader.is(Kind::String)) {
            reader.next();
        }
        state.marks = marks();
        while (reader.is(Kind::Punct, "[") || reader.is(Kind::Int)) {
            Automaton::Edge edge{label(), 0, {}};
            edge.target = check_state(state_ref("in an edge"));
            edge.marks = marks();
            state.edges.push_back(std::move(edge));
        }
    }
    for (const auto &start : automaton.start) {
        check_state(start);
    }
    return std::make_shared<Automaton>(std::move(automaton));
}

/** @brief Open @p filename and forward to parse(std::istream&). */
inline std::shared_ptr<Automaton> parse(const std::string &filename) {
    std::ifstream file(filename, std::ios::binary);
    if (!file.is_open()) {
        throw std::ios_base::failure("Failed to open file: " + filename);
    }
    return parse(file);
}

/**
 * @brief Check that an automaton is a game this solver supports: one start state, a parity acceptance condition,
 *        explicit labels, and marks within the acceptance sets
 *
 * Determinism and completeness are checked when the game is built (make_game()), on BDDs. O(size of the automaton).
 *
 * @throws graphs::GraphValidationError otherwise.
 */
struct GameValidator {
    static void validate(const Automaton &automaton) {
        const auto fail = [](const std::string &msg) { throw graphs::GraphValidationError("HOA game: " + msg); };
        if (automaton.start.size() != 1) {
            fail("expected exactly one start state, got " + std::to_string(automaton.start.size()));
        }
        if (!parity_condition(automaton)) {
            fail("the acceptance condition is not a parity condition in canonical form: " + automaton.acceptance);
        }
        for (std::size_t s = 0; s < automaton.states.size(); ++s) {
            const auto &state = automaton.states[s];
            const auto check_marks = [&](const std::vector<unsigned> &marks) {
                if (std::any_of(marks.begin(), marks.end(), [&](unsigned m) { return m >= automaton.num_sets; })) {
                    fail("state " + std::to_string(s) + ": acceptance set beyond the " +
                         std::to_string(automaton.num_sets) + " of Acceptance");
                }
            };
            check_marks(state.marks);
            for (const auto &edge : state.edges) {
                check_marks(edge.marks);
                if (edge.label == Automaton::NoLabel && state.label == Automaton::NoLabel) {
                    fail("state " + std::to_string(s) + ": implicit labels are not supported");
                }
                if (edge.label != Automaton::NoLabel && state.label != Automaton::NoLabel) {
                    fail("state " + std::to_string(s) + ": both a state label and edge labels");
                }
            }
        }
    }
};

} // namespace hoa
} // namespace parity
} // namespace ggg
