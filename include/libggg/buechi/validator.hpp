#pragma once

#include "libggg/graphs/graph_utilities.hpp"
#include "libggg/graphs/player_utilities.hpp"
#include "libggg/graphs/priority_utilities.hpp"
#include "libggg/graphs/validator.hpp"
#include "libggg/parity/graph.hpp"

namespace ggg {
namespace buechi {

/// Büchi games are parity games with priorities 0 and 1 only; there is no separate Büchi graph type.
using StandardValidator = graphs::CompositeValidator<
    parity::graph::Graph,
    graphs::OutDegreeValidator<1>,
    graphs::UniqueNamesValidator,
    graphs::player_utilities::PlayerValidator<0, 1>,
    graphs::priority_utilities::PriorityValidator<0, 1>>;

} // namespace buechi
} // namespace ggg
