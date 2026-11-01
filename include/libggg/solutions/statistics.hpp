#pragma once

#include <map>
#include <sstream>
#include <string>

namespace ggg {
namespace solutions {

/**
 * @class StatisticsCapability
 * @brief Solver statistics attached to a solution (counters, timings, notes), as key/value strings.
 *
 * Capability: T (statistics)
 *
 * Any solution type that exposes `get_statistics()` is printed by the CLI wrapper: after the solution
 * in plain output, and under the top-level key "statistics" in JSON output.
 */
class StatisticsCapability {
  protected:
    std::map<std::string, std::string> statistics_;

  public:
    void set_statistic(const std::string &key, const std::string &value) { statistics_[key] = value; }

    template <typename T>
    void set_statistic(const std::string &key, const T &value) {
        std::ostringstream s;
        s << value;
        statistics_[key] = s.str();
    }

    std::map<std::string, std::string> get_statistics() const { return statistics_; }
};

/**
 * @brief Adds the statistics capability to any solution type, e.g.
 * `WithStatistics<RSQSolution<Graph, Strategy, long long>>`.
 */
template <typename Base>
class WithStatistics : public Base, public StatisticsCapability {
  public:
    using Base::Base;
};

} // namespace solutions
} // namespace ggg
