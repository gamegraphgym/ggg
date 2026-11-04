#pragma once

/**
 * @file serialize.hpp
 * @brief Plain-text and JSON output of solutions, identifying vertices by name.
 *
 * Works for any solution type: the initial winner, winning regions,
 * strategies and values are written when the solution provides a known
 * `winner` (0 or 1), `get_winning_regions()`, `get_strategies()` and
 * `get_values()` respectively; write_statistics() writes a solution's
 * statistics (HasStatistics).
 */

#include "libggg/solutions/concepts.hpp"
#include "libggg/strategy/deterministic.hpp"
#include "libggg/strategy/finite_memory.hpp"
#include "libggg/strategy/mixing.hpp"
#include "libggg/utils/json_string.hpp"
#include <boost/graph/graph_traits.hpp>
#include <ostream>
#include <sstream>
#include <string>

namespace ggg {
namespace solutions {

namespace detail {

template <typename Solution>
concept HasRegionMap = requires(const Solution &s) { s.get_winning_regions(); };
template <typename Solution>
concept HasStrategyMap = requires(const Solution &s) { s.get_strategies(); };
template <typename Solution>
concept HasValueMap = requires(const Solution &s) { s.get_values(); };

/// Write a map keyed by vertex as `"label": {"name": value, ...}` (JSON) or `Label: {name:value, ...}` (plain).
template <typename GraphType, typename Map, typename WriteValue>
void write_vertex_map(std::ostream &os, const GraphType &graph, const Map &map, bool json, WriteValue write_value) {
    os << '{';
    bool first = true;
    for (const auto &[vertex, value] : map) {
        if (!first) {
            os << ',';
        }
        first = false;
        if (json) {
            os << utils::json_string(graph[vertex].name) << ':';
        } else {
            os << graph[vertex].name << ':';
        }
        write_value(value);
    }
    os << '}';
}

template <typename GraphType, typename Solution>
void write_solution(std::ostream &os, const GraphType &graph, const Solution &solution, bool json) {
    const char *separator = json ? "," : "\n";
    bool first = true;
    const auto member = [&](const char *json_key, const char *plain_label) {
        if (!first) {
            os << separator;
        }
        first = false;
        if (json) {
            os << '"' << json_key << "\":";
        } else {
            os << plain_label << ": ";
        }
    };

    if (json) {
        os << '{';
    }
    if constexpr (HasInitialStateStatus<Solution>) {
        if (solution.winner >= 0) {
            member("initial_winner", "Initial winner");
            os << solution.winner;
        }
    }
    if constexpr (HasRegionMap<Solution>) {
        member("winning_regions", "Winning regions");
        write_vertex_map(os, graph, solution.get_winning_regions(), json, [&](int player) { os << player; });
    }
    if constexpr (HasStrategyMap<Solution>) {
        member("strategy", "Strategy");
        write_vertex_map(os, graph, solution.get_strategies(), json, [&](const auto &s) {
            if (json) {
                strategy::write_json<GraphType>(os, graph, s);
            } else {
                strategy::write_plain<GraphType>(os, graph, s);
            }
        });
    }
    if constexpr (HasValueMap<Solution>) {
        member("values", "Values");
        write_vertex_map(os, graph, solution.get_values(), json, [&](const auto &v) {
            if (json) {
                os << std::to_string(v); // fixed 6 decimals; tests/solver_checks relies on this precision
            } else {
                os << v;
            }
        });
    }
    if (json) {
        os << '}';
    }
}

} // namespace detail

/// Write @p solution as a JSON object; vertices are identified by their `name` property.
template <typename GraphType, typename Solution>
std::string to_json(const GraphType &graph, const Solution &solution) {
    std::ostringstream oss;
    detail::write_solution(oss, graph, solution, true);
    return oss.str();
}

/// Write @p solution in human-readable form; vertices are identified by their `name` property.
template <typename GraphType, typename Solution>
void write_plain(std::ostream &os, const GraphType &graph, const Solution &solution) {
    detail::write_solution(os, graph, solution, false);
}

/**
 * @brief Write the statistics of @p solution: as a JSON object (numbers unquoted), or in plain text as a line
 *        `Statistics:` and one line `  name: value` each, nothing if there are none (as the tools always printed them)
 */
template <HasStatistics Solution>
void write_statistics(std::ostream &os, const Solution &solution, bool json) {
    const auto statistics = solution.get_statistics();
    if (!json) {
        if (!statistics.empty()) {
            os << "Statistics:\n";
            for (const auto &[name, value] : statistics) {
                os << "  " << name << ": " << value << '\n';
            }
        }
        return;
    }
    os << '{';
    bool first = true;
    for (const auto &[name, value] : statistics) {
        if (!first) {
            os << ',';
        }
        first = false;
        os << utils::json_string(name) << ':' << utils::json_value(value);
    }
    os << '}';
}

} // namespace solutions
} // namespace ggg
