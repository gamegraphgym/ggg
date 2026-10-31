#pragma once

#include "libggg/utils/json_string.hpp"
#include <boost/graph/graph_traits.hpp>
#include <ostream>

namespace ggg {
namespace strategy {

/**
 * @brief Deterministic (positional) strategy: the chosen successor vertex.
 *
 * `null_vertex()` means no move is defined.
 */
template <typename GraphType>
using DeterministicStrategy = typename boost::graph_traits<GraphType>::vertex_descriptor;

/// Write the successor's name as JSON, or `null` if no move is defined.
template <typename GraphType>
void write_json(std::ostream &os, const GraphType &graph, const DeterministicStrategy<GraphType> &s) {
    if (s == boost::graph_traits<GraphType>::null_vertex()) {
        os << "null";
    } else {
        os << utils::json_string(graph[s].name);
    }
}

/// Write the successor's name, or `null` if no move is defined.
template <typename GraphType>
void write_plain(std::ostream &os, const GraphType &graph, const DeterministicStrategy<GraphType> &s) {
    if (s == boost::graph_traits<GraphType>::null_vertex()) {
        os << "null";
    } else {
        os << graph[s].name;
    }
}

} // namespace strategy
} // namespace ggg
