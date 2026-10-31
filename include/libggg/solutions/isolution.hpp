#pragma once

#include <ostream>
#include <string>

namespace ggg {
namespace solutions {

/**
 * @class ISolution
 * @brief Minimal solution type that records the winner of the initial state.
 *
 * Capability: I (Initial)
 */
class ISolution {
  public:
    int winner; ///< The winner of the solution: 0 or 1, -1 if unknown.

    /**
     * @brief Default constructor. Initializes as unsolved.
     */
    ISolution() : winner(-1) {}
};

} // namespace solutions
} // namespace ggg
