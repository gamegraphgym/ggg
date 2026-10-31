#pragma once

#include "libggg/strategy/deterministic.hpp"
#include <boost/graph/graph_traits.hpp>
#include <ostream>
#include <utility>
#include <vector>

namespace ggg {
namespace strategy {

/// Mixing (randomised) strategy: successors with their probabilities.
template <typename GraphType>
using MixingStrategy = std::vector<std::pair<typename boost::graph_traits<GraphType>::vertex_descriptor, double>>;

/// Write as `[{"succ": "<name>", "prob": <p>}, ...]`.
template <typename GraphType>
void write_json(std::ostream &os, const GraphType &graph, const MixingStrategy<GraphType> &m) {
    os << '[';
    bool first = true;
    for (const auto &[succ, prob] : m) {
        if (!first) {
            os << ',';
        }
        first = false;
        os << "{\"succ\":";
        write_json<GraphType>(os, graph, succ);
        os << ",\"prob\":" << prob << '}';
    }
    os << ']';
}

/// Write as `[(<name>@<p>),...]`.
template <typename GraphType>
void write_plain(std::ostream &os, const GraphType &graph, const MixingStrategy<GraphType> &m) {
    os << '[';
    bool first = true;
    for (const auto &[succ, prob] : m) {
        if (!first) {
            os << ',';
        }
        first = false;
        os << '(';
        write_plain<GraphType>(os, graph, succ);
        os << '@' << prob << ')';
    }
    os << ']';
}

} // namespace strategy
} // namespace ggg
