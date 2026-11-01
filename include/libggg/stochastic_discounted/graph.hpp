#pragma once
#include "libggg/graphs/discount_utilities.hpp"
#include "libggg/graphs/graph_utilities.hpp"
#include "libggg/graphs/player_utilities.hpp"
#include "libggg/graphs/probability_utilities.hpp"
#include "libggg/graphs/validator.hpp"
#include <boost/graph/depth_first_search.hpp>
#include <boost/graph/filtered_graph.hpp>
#include <boost/range/adaptor/filtered.hpp>
#include <algorithm>
#include <map>
#include <queue>
#include <set>

namespace ggg {
namespace stochastic_discounted {
namespace graph {

// Property field lists
#define STOCHASTIC_DISCOUNTED_VERTEX_FIELDS(X) \
    X(std::string, name, "")                   \
    X(int, player, -1)

#define STOCHASTIC_DISCOUNTED_EDGE_FIELDS(X) \
    X(std::string, label, "")                \
    X(double, weight, 0.0)                   \
    X(double, discount, 0.0)                 \
    X(double, probability, 0.0)

#define STOCHASTIC_DISCOUNTED_GRAPH_FIELDS(X) /* none */

// Instantiate Graph/parse/write in ggg::stochastic_discounted::graph
DEFINE_GAME_GRAPH(STOCHASTIC_DISCOUNTED_VERTEX_FIELDS, STOCHASTIC_DISCOUNTED_EDGE_FIELDS, STOCHASTIC_DISCOUNTED_GRAPH_FIELDS)

#undef STOCHASTIC_DISCOUNTED_VERTEX_FIELDS
#undef STOCHASTIC_DISCOUNTED_EDGE_FIELDS
#undef STOCHASTIC_DISCOUNTED_GRAPH_FIELDS

// Utilities analogous to parity/mean_payoff headers, adapted for discounted games

/**
 * Find vertex by name, or return null_vertex if not found
 */
inline Vertex find_vertex(const Graph &g, const std::string &name) {
    const auto [vb, ve] = boost::vertices(g);
    const auto it = std::find_if(vb, ve, [&g, &name](const auto &v) { return g[v].name == name; });
    return (it != ve) ? *it : boost::graph_traits<Graph>::null_vertex();
}

/**
 * @brief Validator for cycles in player 1 vertices
 *
 * Checks that player 1 vertices form an acyclic subgraph.
 * This is required for stochastic discounted games.
 */
struct CycleValidator {
    template <typename GraphType>
    static void validate(const GraphType &graph) {
        // Local vertex filter functor for player 1 vertices (default-constructible as required by Boost)
        struct LocalPlayer1Filter {
            const GraphType *graph_ptr;
            LocalPlayer1Filter() : graph_ptr(nullptr) {}
            explicit LocalPlayer1Filter(const GraphType &g) : graph_ptr(&g) {}
            bool operator()(typename boost::graph_traits<GraphType>::vertex_descriptor v) const {
                return graph_ptr && (*graph_ptr)[v].player == 1;
            }
        };

        // Create filtered graph showing only player 1 vertices
        auto filtered_graph = boost::make_filtered_graph(
            graph,
            boost::keep_all{},
            LocalPlayer1Filter(graph));

        // Local DFS visitor to detect back edges (cycles) without member templates
        using FilteredGraphT = decltype(filtered_graph);
        using FilteredEdgeT = typename boost::graph_traits<FilteredGraphT>::edge_descriptor;
        struct LocalCycleDetector : public boost::dfs_visitor<> {
            bool has_cycle = false;
            void back_edge(FilteredEdgeT, const FilteredGraphT &) { has_cycle = true; }
        } visitor;
        boost::depth_first_search(filtered_graph, boost::visitor(visitor));

        if (visitor.has_cycle) {
            throw graphs::GraphValidationError(
                "Cycle detected in player 1 vertices (not allowed in stochastic discounted games)");
        }
    }
};

// Standard validators for stochastic discounted graphs
using graphs::NoDuplicateEdgesValidator;
using graphs::OutDegreeValidator;
using graphs::UniqueNamesValidator;
using graphs::discount_utilities::DiscountValidator;
using graphs::player_utilities::PlayerValidator;
using graphs::probability_utilities::ProbabilityValidator;

// Specialized validator wrapper that applies probability and discount validators with filters
struct FilteredValidator {
    template <typename GraphType>
    static void validate(const GraphType &graph) {
        // Validate probabilities only for probabilistic vertices (player == -1)
        auto prob_filter = [](const GraphType &g, auto v) { return g[v].player == -1; };
        ProbabilityValidator::validate(graph, prob_filter);

        // Validate discounts only for non-probabilistic vertices (player != -1)
        auto discount_filter = [](const GraphType &g, auto v) { return g[v].player != -1; };
        DiscountValidator::validate(graph, discount_filter);
    }
};

/**
 * @brief Standard composite validator for stochastic discounted games
 *
 * This validator checks:
 * - Players are -1 (probabilistic), 0, or 1
 * - All vertices have at least one outgoing edge
 * - Probabilities on edges from probabilistic vertices (player == -1) are in (0,1] and sum to 1.0
 * - Discount factors on edges from non-probabilistic vertices (player != -1) are in (0,1)
 * - No duplicate edges exist
 * - No cycles exist within player 1 vertices
 */
using StandardValidator = graphs::CompositeValidator<
    Graph,
    PlayerValidator<-1, 0, 1>,
    OutDegreeValidator<1>,
    FilteredValidator,
    NoDuplicateEdgesValidator,
    UniqueNamesValidator,
    CycleValidator>;

inline double get_min_discount(const Graph &g) {
    if (boost::num_edges(g) == 0) {
        return 1.0;
    }
    const auto [eb, ee] = boost::edges(g);
    const auto it = std::min_element(eb, ee, [&g](const auto &a, const auto &b) { return g[a].discount < g[b].discount; });
    return g[*it].discount;
}

inline double get_max_discount(const Graph &g) {
    if (boost::num_edges(g) == 0) {
        return 0.0;
    }
    const auto [eb, ee] = boost::edges(g);
    const auto it = std::max_element(eb, ee, [&g](const auto &a, const auto &b) { return g[a].discount < g[b].discount; });
    return g[*it].discount;
}

inline std::map<double, int> get_weight_distribution(const Graph &g) {
    std::map<double, int> dist;
    const auto [eb, ee] = boost::edges(g);
    std::for_each(eb, ee, [&g, &dist](const auto &e) { dist[g[e].weight]++; });
    return dist;
}

inline auto get_non_probabilistic_vertices(const Graph &g) {
    const auto [vb, ve] = boost::vertices(g);
    return boost::make_iterator_range(vb, ve) | boost::adaptors::filtered([&g](const auto &v) { return g[v].player != -1; });
}

/// Distribution over the player vertices reached from the probabilistic vertex `c` through probabilistic vertices.
inline std::map<Vertex, double> get_probabilistic_distribution(const Graph &g, Vertex c) {
    std::map<Vertex, double> reachable;
    std::queue<std::pair<Vertex, double>> q;
    std::set<Vertex> visited;
    q.push({c, 1.0});

    while (!q.empty()) {
        auto [cur, prob] = q.front();
        q.pop();
        if (visited.count(cur)) {
            continue;
        }
        visited.insert(cur);

        const auto [ob, oe] = boost::out_edges(cur, g);
        for (auto it = ob; it != oe; ++it) {
            auto succ = boost::target(*it, g);
            double edge_prob = g[*it].probability;
            double total = prob * edge_prob;
            if (g[succ].player == -1) {
                if (!visited.count(succ)) {
                    q.push({succ, total});
                }
            } else {
                reachable[succ] += total;
            }
        }
    }
    return reachable;
}

/// Distribution over the player vertices reached by the edge source -> successor (empty for a probabilistic source).
inline std::map<Vertex, double> get_reachable_through_probabilistic(const Graph &g, Vertex source, Vertex successor) {
    if (g[source].player == -1) {
        return {};
    }
    if (g[successor].player == -1) {
        return get_probabilistic_distribution(g, successor);
    }
    return {{successor, 1.0}};
}

} // namespace graph
} // namespace stochastic_discounted
} // namespace ggg
