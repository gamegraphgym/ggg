#pragma once

#include "libggg/graphs/dot_reader.hpp"
#include "libggg/graphs/validator.hpp"
#include "libggg/utils/logging.hpp"
#include <boost/graph/adjacency_list.hpp>
#include <boost/graph/graph_traits.hpp>
#include <boost/lexical_cast.hpp>
#include <algorithm>
#include <array>
#include <fstream>
#include <iomanip>
#include <limits>
#include <memory>
#include <numeric>
#include <set>
#include <sstream>
#include <stdexcept>
#include <string>
#include <string_view>
#include <type_traits>
#include <vector>

namespace ggg {
/**
 * @file graph_utilities.hpp
 * @brief Graph utilities for creating type-safe Boost.Graph wrappers with DOT format I/O support
 *
 * This header provides a macro-based system for generating complete graph classes with
 * custom vertex, edge, and graph properties, along with parsing and serialization capabilities.
 */
/**
 * @defgroup graphs Graph utilities
 * @brief Utilities and macros for defining game graphs (vertex/edge/graph properties and DOT I/O)
 *
 * This module exposes the macro `DEFINE_GAME_GRAPH` which generates a strongly-typed
 * Boost.Graph-based graph type in the call-site namespace along with parser/writer helpers.
 *
 * Note: many small helper-macro implementation details are internal and therefore are not
 * documented individually here; document the generated API surface via the `DEFINE_GAME_GRAPH`
 * macro documentation below.
 * @{
 */
namespace graphs {

namespace detail {
struct DotValueFormatter {
    template <typename T>
    std::string operator()(const T &value) const {
        std::ostringstream oss;
        if constexpr (std::is_floating_point_v<std::remove_cv_t<std::remove_reference_t<T>>>) {
            oss << std::setprecision(std::numeric_limits<std::remove_cv_t<std::remove_reference_t<T>>>::max_digits10)
                << value;
        } else {
            oss << value;
        }
        return oss.str();
    }
};

/// @p value as Boost's write_graphviz() wrote it: as it is if it is an identifier [A-Za-z_][A-Za-z0-9_]* or a
/// numeral -?(\.[0-9]*|[0-9]+(\.[0-9]*)?), otherwise in quotes with each `"` escaped (and nothing else).
inline std::string dot_escape(const std::string &value) {
    const auto is_digit = [](char c) { return c >= '0' && c <= '9'; };
    const auto is_word = [&is_digit](char c) {
        return (c >= 'a' && c <= 'z') || (c >= 'A' && c <= 'Z') || c == '_' || is_digit(c);
    };
    const auto digits_from = [&](std::size_t i) { return std::all_of(value.begin() + static_cast<std::ptrdiff_t>(i), value.end(), is_digit); };
    bool plain = false;
    if (!value.empty() && !is_digit(value[0]) && is_word(value[0])) {
        plain = std::all_of(value.begin(), value.end(), is_word);
    } else {
        const std::size_t sign = !value.empty() && value[0] == '-' ? 1 : 0;
        std::size_t i = sign;
        while (i < value.size() && is_digit(value[i])) {
            ++i;
        }
        plain = i < value.size() ? value[i] == '.' && digits_from(i + 1) : i > sign;
    }
    if (plain) {
        return value;
    }
    std::string quoted = "\"";
    for (const char c : value) {
        quoted += c == '"' ? "\\\"" : std::string(1, c);
    }
    return quoted + "\"";
}

/// A field of a vertex, edge or graph bundle @p Props, written as a DOT attribute.
template <typename Props>
struct DotField {
    std::string_view name;
    std::string (*value)(const Props &); ///< The field's value, formatted with DotValueFormatter.
};

/// " [k=v, ...]" for the @p fields of @p props other than @p skip, or nothing if there are none.
template <typename Props>
void write_dot_attributes(std::ostream &os, const std::vector<DotField<Props>> &fields, const Props &props,
                          std::string_view skip = {}) {
    bool first = true;
    for (const auto &field : fields) {
        if (field.name != skip) {
            os << (first ? " [" : ", ") << field.name << '=' << dot_escape(field.value(props));
            first = false;
        }
    }
    if (!first) {
        os << ']';
    }
}

/**
 * @brief Write @p g in DOT as Boost's write_graphviz_dp() did, with each vertex identified by its name
 *
 * Fields are written in the order of their names. Graph fields, which Boost could not write, are written as
 * `k=v;` statements after the header.
 * Time O(n + m) for n vertices and m edges, plus the formatting of each value.
 */
template <typename Graph, typename VertexProps, typename EdgeProps, typename GraphProps>
void write_dot_graph(std::ostream &os, const Graph &g, const std::vector<DotField<VertexProps>> &vertex_fields,
                     const std::vector<DotField<EdgeProps>> &edge_fields,
                     const std::vector<DotField<GraphProps>> &graph_fields) {
    os << "digraph G {\n";
    for (const auto &field : graph_fields) {
        os << field.name << '=' << dot_escape(field.value(g[boost::graph_bundle])) << ";\n";
    }
    const auto [vertices_begin, vertices_end] = boost::vertices(g);
    for (const auto v : boost::make_iterator_range(vertices_begin, vertices_end)) {
        os << dot_escape(g[v].name);
        write_dot_attributes(os, vertex_fields, g[v], "name");
        os << ";\n";
    }
    const auto [edges_begin, edges_end] = boost::edges(g);
    for (const auto e : boost::make_iterator_range(edges_begin, edges_end)) {
        os << dot_escape(g[boost::source(e, g)].name) << "->" << dot_escape(g[boost::target(e, g)].name) << ' ';
        write_dot_attributes(os, edge_fields, g[e]);
        os << ";\n";
    }
    os << "}\n";
}

/// @p fields sorted by name, the order in which Boost's write_graphviz_dp() wrote attributes.
template <typename Props>
std::vector<DotField<Props>> sorted_dot_fields(std::vector<DotField<Props>> fields) {
    std::sort(fields.begin(), fields.end(), [](const auto &a, const auto &b) { return a.name < b.name; });
    return fields;
}

/// A DOT attribute value as a field of type T, converted as Boost's read_graphviz() did: boost::lexical_cast, and
/// an empty value as T{}.
template <typename T>
T dot_value(const std::string &value) {
    if constexpr (std::is_same_v<T, std::string>) {
        return value;
    } else {
        return value.empty() ? T{} : boost::lexical_cast<T>(value);
    }
}

/// Call @p set(key, value) for the last value of each attribute only: as in Boost's read_graphviz(), an earlier
/// value of the same attribute is never converted. O(k^2) for k attributes.
/// shortcut: quadratic per element (0.5 s for 20000 attributes on one node); use a set of seen keys if such files appear.
template <typename Set>
void apply_last_values(const DotGraph::Attributes &attributes, Set set) {
    for (std::size_t i = 0; i < attributes.size(); ++i) {
        const std::string &key = attributes[i].first;
        const auto later = std::find_if(attributes.begin() + static_cast<std::ptrdiff_t>(i) + 1, attributes.end(),
                                        [&key](const auto &attribute) { return attribute.first == key; });
        if (later == attributes.end()) {
            set(key, attributes[i].second);
        }
    }
}

/**
 * @brief Build a graph from @p dot as Boost's read_graphviz() did
 *
 * Vertices are created in the order of their sorted DOT ids, a vertex without a name is named by its id, and the
 * last value of each attribute is set with @p set_attribute(props, key, value) on the vertex, edge or graph bundle.
 * Time O(m + n log n) for n nodes and m edges, plus O(k^2) for a node or edge with k attributes.
 *
 * @throws std::runtime_error on a repeated edge, or what @p set_attribute throws.
 */
template <typename Graph, typename SetAttribute>
std::shared_ptr<Graph> build_dot_graph(const DotGraph &dot, SetAttribute set_attribute) {
    auto g = std::make_shared<Graph>();
    std::vector<std::size_t> order(dot.node_ids.size());
    std::iota(order.begin(), order.end(), std::size_t{0});
    // Boost numbered vertices in sorted id order; solver output and the tests depend on it.
    std::sort(order.begin(), order.end(), [&dot](std::size_t a, std::size_t b) { return dot.node_ids[a] < dot.node_ids[b]; });
    std::vector<typename boost::graph_traits<Graph>::vertex_descriptor> vertex(order.size());
    for (const std::size_t i : order) {
        vertex[i] = boost::add_vertex(*g);
        auto &props = (*g)[vertex[i]];
        apply_last_values(dot.node_attributes[i], [&](const std::string &key, const std::string &value) {
            set_attribute(props, key, value);
        });
        if (props.name.empty()) {
            props.name = dot.node_ids[i];
        }
    }
    for (const auto &edge : dot.edges) {
        const auto added = boost::add_edge(vertex[edge.source], vertex[edge.target], *g);
        if (!added.second) {
            throw std::runtime_error("repeated edge (" + dot.node_ids[edge.source] + "," + dot.node_ids[edge.target] + ")");
        }
        auto &props = (*g)[added.first];
        apply_last_values(edge.attributes, [&](const std::string &key, const std::string &value) {
            set_attribute(props, key, value);
        });
    }
    auto &graph_props = (*g)[boost::graph_bundle];
    apply_last_values(dot.graph_attributes, [&](const std::string &key, const std::string &value) {
        set_attribute(graph_props, key, value);
    });
    return g;
}
} // namespace detail

/**
 * @brief Validator for out-degree range of vertices
 *
 * This validator checks that all vertices have an out-degree within a specified
 * range [MinOutDegree, MaxOutDegree]. Useful for ensuring game graphs have valid
 * moves and bounded branching factor.
 *
 * @tparam MinOutDegree Minimum required out-degree (default: 0, meaning no minimum check)
 * @tparam MaxOutDegree Maximum allowed out-degree (default: unlimited, meaning no maximum check)
 *
 * Example usage:
 * @code
 * // Require at least one outgoing edge per vertex
 * OutDegreeValidator<1>::validate(graph);
 *
 * // Require between 2 and 5 outgoing edges per vertex
 * OutDegreeValidator<2, 5>::validate(graph);
 *
 * // Require exactly 3 outgoing edges per vertex
 * OutDegreeValidator<3, 3>::validate(graph);
 *
 * // Require at most 10 outgoing edges per vertex (no minimum)
 * OutDegreeValidator<0, 10>::validate(graph);
 * @endcode
 */
template <std::size_t MinOutDegree = 0, std::size_t MaxOutDegree = std::numeric_limits<std::size_t>::max()>
struct OutDegreeValidator {
    static_assert(MinOutDegree <= MaxOutDegree, "MinOutDegree must be <= MaxOutDegree");

    template <typename GraphType>
    static void validate(const GraphType &graph) {
        const auto [vertices_begin, vertices_end] = boost::vertices(graph);
        for (const auto &vertex : boost::make_iterator_range(vertices_begin, vertices_end)) {
            const auto out_deg = boost::out_degree(vertex, graph);
            if constexpr (MinOutDegree > 0) {
                if (out_deg < MinOutDegree) {
                    throw GraphValidationError(
                        "Vertex '" + graph[vertex].name +
                        "' has out-degree " + std::to_string(out_deg) +
                        " (must be >= " + std::to_string(MinOutDegree) + ")");
                }
            }
            if constexpr (MaxOutDegree < std::numeric_limits<std::size_t>::max()) {
                if (out_deg > MaxOutDegree) {
                    throw GraphValidationError(
                        "Vertex '" + graph[vertex].name +
                        "' has out-degree " + std::to_string(out_deg) +
                        " (must be <= " + std::to_string(MaxOutDegree) + ")");
                }
            }
        }
    }
};

/**
 * @brief Validator that checks that every vertex has a non-empty, unique name
 *
 * Names identify vertices in solver output, so they must be unambiguous.
 */
struct UniqueNamesValidator {
    template <typename GraphType>
    static void validate(const GraphType &graph) {
        std::set<std::string> seen;
        const auto [vertices_begin, vertices_end] = boost::vertices(graph);
        for (const auto &vertex : boost::make_iterator_range(vertices_begin, vertices_end)) {
            const auto &name = graph[vertex].name;
            if (name.empty()) {
                throw GraphValidationError("Vertex " + std::to_string(vertex) + " has no name");
            }
            if (!seen.insert(name).second) {
                throw GraphValidationError("Vertex name '" + name + "' is not unique");
            }
        }
    }
};

/**
 * Exception thrown on graph parsing errors.
 */
struct ParseError : public std::runtime_error {
    explicit ParseError(const std::string &msg) : std::runtime_error(msg) {}
};

namespace detail {
/// The rest of @p in, read in chunks: much faster than an istreambuf_iterator. Unlike `out << in.rdbuf()`, which
/// swallows them, read errors and std::bad_alloc reach the caller instead of cutting the input short.
inline std::string read_all(std::istream &in) {
    std::string text;
    if (auto *const buffer = in.rdbuf()) {
        std::array<char, std::size_t{1} << 16> chunk{};
        for (std::streamsize n = 0; (n = buffer->sgetn(chunk.data(), chunk.size())) > 0;) {
            text.append(chunk.data(), static_cast<std::size_t>(n));
        }
    }
    return text;
}
} // namespace detail

// --- Helper macros for property struct field generation ---
#define PROPERTY_STRUCT_FIELD(type, name, default_val) type name{default_val};

// Within set_dot_attribute (key, value and props in scope): set the field named key, if there is one.
#define SET_DOT_FIELD_IMPL(type, name, ...)                       \
    if (key == #name) {                                           \
        props.name = ggg::graphs::detail::dot_value<type>(value); \
        return;                                                   \
    }

// Within a braced list of ggg::graphs::detail::DotField<Props> (Props in scope): the field, formatted for writing.
#define DOT_FIELD_IMPL(type, name, ...) \
    {#name, [](const Props &props) { return ggg::graphs::detail::DotValueFormatter{}(props.name); }},

// Helper macros for generating add_vertex and add_edge parameters
#define ADD_VERTEX_PARAM(type, name, ...) , const type &name
#define ADD_VERTEX_ASSIGN(type, name, ...) v.name = name;
#define ADD_EDGE_PARAM(type, name, ...) , const type &name
#define ADD_EDGE_ASSIGN(type, name, ...) e.name = name;

/**
 * @def DEFINE_GAME_GRAPH(VERTEX_FIELDS, EDGE_FIELDS, GRAPH_FIELDS)
 * @brief Generates a complete Boost.Graph-based game graph type and helper functions.
 *
 * This macro expands in the call-site namespace and creates:
 *  - internal structs: detail_graphxx::VertexProps, EdgeProps, GraphProps
 *  - using Graph = boost::adjacency_list<...>
 *  - using Vertex, Edge, VertexIterator, EdgeIterator, OutEdgeIterator
 *  - set_dot_attribute(VertexProps&|EdgeProps&|GraphProps&, key, value)
 *  - Vertex add_vertex(Graph&, (params from VERTEX_FIELDS))
 *  - std::pair<Edge,bool> add_edge(Graph&, Vertex, Vertex, (params from EDGE_FIELDS))
 *  - std::shared_ptr<Graph> parse_dot(std::istream&), parse_dot(const std::string&)
 *  - void write_dot(const Graph&, std::ostream&), write_dot(const Graph&, const std::string&)
 *
 * @param VERTEX_FIELDS Macro that expands a field macro to declare vertex fields
 *                      (F(type, name, default_value) ...)
 * @param EDGE_FIELDS   Macro that expands a field macro to declare edge fields
 *                      (F(type, name, default_value) ...)
 * @param GRAPH_FIELDS  Macro that expands a field macro to declare graph-level fields
 *                      (F(type, name, default_value) ...)
 *
 * @note Each field entry must supply a default value as the third argument. Omitting the
 *       default value will result in a compilation error.
 *
 * @note Doxygen cannot see the expanded declarations produced by this macro. This macro-level
 *       documentation describes the API surface the macro generates in the call-site namespace.
 *
 * @code
 * #define VERTEX_FIELDS(F)      \
 *     F(std::string, name, "") \
 *     F(int, value, 0)
 * #define EDGE_FIELDS(F)   F(double, weight, 0.0)
 * #define GRAPH_FIELDS(F)  F(std::string, title, "")
 * DEFINE_GAME_GRAPH(VERTEX_FIELDS, EDGE_FIELDS, GRAPH_FIELDS)
 * @endcode
 */
#define DEFINE_GAME_GRAPH(VERTEX_FIELDS, EDGE_FIELDS, GRAPH_FIELDS)                                    \
    /* Property structs (internal linkage in call-site namespace) */                                   \
    namespace detail_graphxx {                                                                         \
    struct VertexProps {                                                                               \
        VERTEX_FIELDS(PROPERTY_STRUCT_FIELD)                                                           \
    };                                                                                                 \
    struct EdgeProps {                                                                                 \
        EDGE_FIELDS(PROPERTY_STRUCT_FIELD)                                                             \
    };                                                                                                 \
    struct GraphProps {                                                                                \
        GRAPH_FIELDS(PROPERTY_STRUCT_FIELD)                                                            \
    };                                                                                                 \
    }                                                                                                  \
    /* Graph type alias (public in call-site namespace) */                                             \
    using Graph = boost::adjacency_list<                                                               \
        boost::setS,                                                                                   \
        boost::vecS,                                                                                   \
        boost::bidirectionalS,                                                                         \
        detail_graphxx::VertexProps,                                                                   \
        detail_graphxx::EdgeProps,                                                                     \
        detail_graphxx::GraphProps>;                                                                   \
    /* Type aliases for convenience */                                                                 \
    using Vertex = boost::graph_traits<Graph>::vertex_descriptor;                                      \
    using Edge = boost::graph_traits<Graph>::edge_descriptor;                                          \
    using VertexIterator = boost::graph_traits<Graph>::vertex_iterator;                                \
    using EdgeIterator = boost::graph_traits<Graph>::edge_iterator;                                    \
    using OutEdgeIterator = boost::graph_traits<Graph>::out_edge_iterator;                             \
    /** @brief Set the field named @p key of a vertex, edge or graph to the DOT value @p value;        \
     *         other keys are ignored. Throws boost::bad_lexical_cast if the value does not fit. */    \
    inline void set_dot_attribute([[maybe_unused]] detail_graphxx::VertexProps &props,                 \
                                  [[maybe_unused]] const std::string &key,                             \
                                  [[maybe_unused]] const std::string &value) {                         \
        VERTEX_FIELDS(SET_DOT_FIELD_IMPL)                                                              \
    }                                                                                                  \
    inline void set_dot_attribute([[maybe_unused]] detail_graphxx::EdgeProps &props,                   \
                                  [[maybe_unused]] const std::string &key,                             \
                                  [[maybe_unused]] const std::string &value) {                         \
        EDGE_FIELDS(SET_DOT_FIELD_IMPL)                                                                \
    }                                                                                                  \
    inline void set_dot_attribute([[maybe_unused]] detail_graphxx::GraphProps &props,                  \
                                  [[maybe_unused]] const std::string &key,                             \
                                  [[maybe_unused]] const std::string &value) {                         \
        GRAPH_FIELDS(SET_DOT_FIELD_IMPL)                                                               \
    }                                                                                                  \
    /**                                                                                                \
     * @brief Add a vertex with the provided property values                                           \
     * @param graph The graph to which the vertex is added                                             \
     * @param ...   Values for each vertex property as declared by VERTEX_FIELDS                       \
     * @returns The descriptor of the newly added vertex                                               \
     *                                                                                                 \
     * The parameter list is generated from the VERTEX_FIELDS macro; see the                           \
     * macro-level documentation for details. */                                                       \
    inline Vertex add_vertex(Graph &graph VERTEX_FIELDS(ADD_VERTEX_PARAM)) {                           \
        Vertex vertex = boost::add_vertex(graph);                                                      \
        auto &v = graph[vertex];                                                                       \
        VERTEX_FIELDS(ADD_VERTEX_ASSIGN)                                                               \
        return vertex;                                                                                 \
    }                                                                                                  \
    /**                                                                                                \
     * @brief Add an edge between two vertices with the provided property values                       \
     * @param graph  The graph to which the edge is added                                              \
     * @param source Source vertex descriptor                                                          \
     * @param target Target vertex descriptor                                                          \
     * @param ...    Values for each edge property as declared by EDGE_FIELDS                          \
     * @returns A pair of (edge_descriptor, success_flag)                                              \
     *                                                                                                 \
     * The parameter list after `target` is generated from the EDGE_FIELDS macro. */                   \
    inline std::pair<Edge, bool> add_edge(Graph &graph,                                                \
                                          Vertex source, Vertex target EDGE_FIELDS(ADD_EDGE_PARAM)) {  \
        auto result = boost::add_edge(source, target, graph);                                          \
        if (result.second) {                                                                           \
            auto &e = graph[result.first];                                                             \
            EDGE_FIELDS(ADD_EDGE_ASSIGN)                                                               \
        }                                                                                              \
        return result;                                                                                 \
    }                                                                                                  \
    /** @name Parser utilities                                                                         \
     *  Functions to parse graphs from DOT format.                                                     \
     *  @{ */                                                                                          \
    /**                                                                                                \
     * @brief Parse a graph from an input stream in DOT format                                         \
     * @param in Input stream containing DOT-formatted graph data                                      \
     * @returns Shared pointer to the parsed Graph                                                     \
     * @throws ggg::graphs::ParseError on malformed or unsupported DOT (see                            \
     *         ggg::graphs::detail::DotReader), a value that does not fit its                          \
     *         field, or a repeated edge                                                               \
     *                                                                                                 \
     * Reads the DOT text with ggg::graphs::detail::read_dot() and builds the graph as Boost's         \
     * read_graphviz() did (ggg::graphs::detail::build_dot_graph()); attributes that name no field     \
     * are ignored. Time O(text + m + n log n) for n vertices and m edges. */                          \
    inline std::shared_ptr<Graph> parse_dot(std::istream &in) {                                        \
        LGG_DEBUG("Starting DOT graph parsing from stream");                                           \
        const std::string text = ggg::graphs::detail::read_all(in);                                    \
        try {                                                                                          \
            return ggg::graphs::detail::build_dot_graph<Graph>(                                        \
                ggg::graphs::detail::read_dot(text),                                                   \
                [](auto &props, const std::string &key, const std::string &value) {                    \
                    set_dot_attribute(props, key, value);                                              \
                });                                                                                    \
        } catch (const std::exception &e) {                                                            \
            throw ggg::graphs::ParseError(std::string("DOT parsing error: ") + e.what());              \
        }                                                                                              \
    }                                                                                                  \
    /**                                                                                                \
     * @brief Parse a graph from a DOT file                                                            \
     * @param fn Path to the DOT file to read                                                          \
     * @returns Shared pointer to the parsed Graph                                                     \
     * @throws std::ios_base::failure if the file cannot be opened, and ggg::graphs::ParseError as     \
     *         parse_dot(std::istream&)                                                                \
     *                                                                                                 \
     * Convenience overload that opens the file and forwards to parse_dot(std::istream&). */           \
    inline std::shared_ptr<Graph> parse_dot(const std::string &fn) {                                   \
        LGG_DEBUG("Parsing DOT file: ", fn);                                                           \
        std::ifstream file(fn);                                                                        \
        if (!file.is_open()) {                                                                         \
            throw std::ios_base::failure(std::string("Failed to open file: ") + fn);                   \
        }                                                                                              \
        return parse_dot(file);                                                                        \
    }                                                                                                  \
    /** @} */                                                                                          \
    /* Writer utilities (public in call-site namespace) */                                             \
    /**                                                                                                \
     * @brief Serialize a graph to an output stream in DOT format                                      \
     * @param g  The graph to serialize                                                                \
     * @param os Output stream to receive DOT-formatted data                                           \
     * @throws std::ios_base::failure if the stream enters a bad state after writing                   \
     *                                                                                                 \
     * Writes each field as an attribute, in the order of the field names, as Boost's write_graphviz() \
     * did (ggg::graphs::detail::write_dot_graph()). Time O(n + m) for n vertices and m edges. */      \
    inline void write_dot(const Graph &g, std::ostream &os) {                                          \
        using ggg::graphs::detail::DotField;                                                           \
        using ggg::graphs::detail::sorted_dot_fields;                                                  \
        const auto vertex_fields = [] {                                                                \
            using Props = detail_graphxx::VertexProps;                                                 \
            return sorted_dot_fields(std::vector<DotField<Props>>{VERTEX_FIELDS(DOT_FIELD_IMPL)});     \
        }();                                                                                           \
        const auto edge_fields = [] {                                                                  \
            using Props = detail_graphxx::EdgeProps;                                                   \
            return sorted_dot_fields(std::vector<DotField<Props>>{EDGE_FIELDS(DOT_FIELD_IMPL)});       \
        }();                                                                                           \
        const auto graph_fields = [] {                                                                 \
            using Props = detail_graphxx::GraphProps;                                                  \
            return sorted_dot_fields(std::vector<DotField<Props>>{GRAPH_FIELDS(DOT_FIELD_IMPL)});      \
        }();                                                                                           \
        ggg::graphs::detail::write_dot_graph(os, g, vertex_fields, edge_fields, graph_fields);         \
        os.flush(); /* so that the check sees errors of the device too, as Boost's std::endl did */    \
        if (!os.good()) {                                                                              \
            throw std::ios_base::failure("Failed to write graph to output stream");                    \
        }                                                                                              \
    }                                                                                                  \
    /**                                                                                                \
     * @brief Serialize a graph to a DOT file                                                          \
     * @param g  The graph to serialize                                                                \
     * @param fn Path to the output file                                                               \
     * @throws std::ios_base::failure on failure to open or write the output file                      \
     *                                                                                                 \
     * Convenience overload that opens the file and forwards to write_dot(std::ostream&). */           \
    inline void write_dot(const Graph &g, const std::string &fn) {                                     \
        std::ofstream file(fn);                                                                        \
        if (!file.is_open()) {                                                                         \
            throw std::ios_base::failure(std::string("Failed to open file for writing: ") + fn);       \
        }                                                                                              \
        write_dot(g, file);                                                                            \
    }

} // namespace graphs
/** @} */
} // namespace ggg
