#pragma once

#include "libggg/solutions/qsolution.hpp"
#include "libggg/solutions/rsolution.hpp"
#include "libggg/solutions/ssolution.hpp"
#include "libggg/strategy/deterministic.hpp"

namespace ggg {
namespace solutions {

/**
 * @class RSQSolution
 * @brief Convenience solution combining Regions, Strategies and Quantitative values.
 *
 * Capability: R + S + Q
 *
 * RSQSolution aggregates `RSolution`, `SSolution` and `QSolution` to provide
 * regions, strategies and per-vertex quantitative values in a single type.
 */
template <typename GraphType, typename StrategyType = ggg::strategy::DeterministicStrategy<GraphType>, typename ValueType = double>
class RSQSolution : public RSolution<GraphType>, public SSolution<GraphType, StrategyType>, public QSolution<GraphType, ValueType> {
  public:
    RSQSolution() = default;
};

} // namespace solutions
} // namespace ggg
