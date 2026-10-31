#pragma once

#include "libggg/strategy/deterministic.hpp"
#include <boost/graph/graph_traits.hpp>
#include <ostream>
#include <utility>

namespace ggg {
namespace strategy {

/// Finite-memory strategy: the chosen successor and the next memory state.
template <typename GraphType>
using FiniteMemoryStrategy = std::pair<typename boost::graph_traits<GraphType>::vertex_descriptor, int>;

/// Write as `{"move": "<successor name>", "memory": <state>}`.
template <typename GraphType>
void write_json(std::ostream &os, const GraphType &graph, const FiniteMemoryStrategy<GraphType> &fm) {
    os << "{\"move\":";
    write_json<GraphType>(os, graph, fm.first);
    os << ",\"memory\":" << fm.second << '}';
}

/// Write as `(<successor name>,<state>)`.
template <typename GraphType>
void write_plain(std::ostream &os, const GraphType &graph, const FiniteMemoryStrategy<GraphType> &fm) {
    os << '(';
    write_plain<GraphType>(os, graph, fm.first);
    os << ',' << fm.second << ')';
}

} // namespace strategy
} // namespace ggg
