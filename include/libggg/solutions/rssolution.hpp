#pragma once

#include "libggg/solutions/rsolution.hpp"
#include "libggg/solutions/ssolution.hpp"
#include "libggg/strategy/deterministic.hpp"

namespace ggg {
namespace solutions {

/**
 * @class RSSolution
 * @brief Convenience solution combining Regions (R) and Strategies (S).
 *
 * Capability: R + S
 *
 * RSSolution aggregates `RSolution` and `SSolution` to provide both winning-region
 * information and positional strategies in a single type suitable as a solver return.
 */
template <typename GraphType, typename StrategyType = ggg::strategy::DeterministicStrategy<GraphType>>
class RSSolution : public RSolution<GraphType>, public SSolution<GraphType, StrategyType> {
  public:
    RSSolution() = default;
};

} // namespace solutions
} // namespace ggg
