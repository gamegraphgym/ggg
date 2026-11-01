#pragma once
#include "libggg/graphs/discount_utilities.hpp"
#include "libggg/graphs/graph_utilities.hpp"
#include "libggg/graphs/player_utilities.hpp"
#include "libggg/graphs/probability_utilities.hpp"
#include "libggg/graphs/validator.hpp"
#include "libggg/graphs/weight_utilities.hpp"
#include <boost/graph/filtered_graph.hpp>
#include <boost/graph/strong_components.hpp>
#include <boost/range/adaptor/filtered.hpp>
#include <algorithm>
#include <cassert>
#include <functional>
#include <map>
#include <utility>
#include <vector>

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

/// Distribution over player vertices, as {vertex: probability}.
using Distribution = std::map<Vertex, double>;

/**
 * @brief Strongly connected components of the subgraph of probabilistic vertices.
 *
 * Returns the component of every vertex (-1 for player vertices) and the number of components. Components are
 * numbered in reverse topological order: an edge between two components leads to the lower number.
 */
inline std::pair<std::vector<int>, int> get_probabilistic_components(const Graph &g) {
    std::vector<int> component(boost::num_vertices(g), -1);
    const std::function<bool(Vertex)> is_probabilistic = [&g](Vertex v) { return g[v].player == -1; };
    const auto probabilistic = boost::make_filtered_graph(g, boost::keep_all{}, is_probabilistic);
    const int count = boost::strong_components(
        probabilistic, boost::make_iterator_property_map(component.begin(), boost::get(boost::vertex_index, g)));
    return {component, count};
}

/**
 * @brief Validator for closed cycles of probabilistic vertices
 *
 * Rejects a strongly connected set of probabilistic vertices with no edge leaving it: a play entering it never
 * reaches a player vertex again, so the distribution it induces over player vertices is undefined.
 */
struct ProbabilisticCycleValidator {
    static void validate(const Graph &graph) {
        const auto [component, count] = get_probabilistic_components(graph);
        std::vector<bool> has_exit(count, false);
        for (const auto e : boost::make_iterator_range(boost::edges(graph))) {
            const int c = component[boost::source(e, graph)];
            if (c >= 0 && component[boost::target(e, graph)] != c) {
                has_exit[c] = true;
            }
        }
        for (const auto v : boost::make_iterator_range(boost::vertices(graph))) {
            if (component[v] >= 0 && !has_exit[component[v]]) {
                throw graphs::GraphValidationError("Probabilistic vertex " + graph[v].name +
                                                   " is on a cycle of probabilistic vertices that never reaches a player vertex");
            }
        }
    }
};

// Standard validators for stochastic discounted graphs
using graphs::OutDegreeValidator;
using graphs::UniqueNamesValidator;
using graphs::discount_utilities::DiscountValidator;
using graphs::player_utilities::PlayerValidator;
using graphs::probability_utilities::ProbabilityValidator;
using graphs::weight_utilities::EdgeWeightValidator;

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
 * - Edge weights are finite
 * - Every cycle of probabilistic vertices can be left (no closed probabilistic cycles)
 */
using StandardValidator = graphs::CompositeValidator<
    Graph,
    PlayerValidator<-1, 0, 1>,
    OutDegreeValidator<1>,
    FilteredValidator,
    EdgeWeightValidator<>,
    UniqueNamesValidator,
    ProbabilisticCycleValidator>;

inline auto get_non_probabilistic_vertices(const Graph &g) {
    const auto [vb, ve] = boost::vertices(g);
    return boost::make_iterator_range(vb, ve) | boost::adaptors::filtered([&g](const auto &v) { return g[v].player != -1; });
}

/**
 * @brief The distribution over player vertices that entering each vertex leads to.
 *
 * A player vertex leads to itself. A probabilistic vertex c leads to the absorption distribution of the Markov chain
 * on the probabilistic vertices, x(c) = sum_t p(c,t) x(t). Each strongly connected component of probabilistic
 * vertices is solved as a linear system, in reverse topological order. Requires ProbabilisticCycleValidator.
 *
 * Time O(sum_S |S|^3 + E * P) and space O(V * P), for the components S and P player vertices.
 */
inline std::vector<Distribution> get_probabilistic_distributions(const Graph &g) {
    std::vector<Distribution> dist(boost::num_vertices(g));
    const auto [component, count] = get_probabilistic_components(g);
    std::vector<std::vector<Vertex>> members(count);
    std::vector<std::size_t> index(boost::num_vertices(g));
    for (const auto v : boost::make_iterator_range(boost::vertices(g))) {
        if (component[v] >= 0) {
            index[v] = members[component[v]].size();
            members[component[v]].push_back(v);
        } else {
            dist[v] = {{v, 1.0}};
        }
    }
    for (int c = 0; c < count; ++c) {
        // Solve (I - Q) x = r, where Q holds the edges inside the component and r the mass leaving it.
        const auto &vs = members[c];
        const std::size_t k = vs.size();
        std::vector<std::vector<double>> a(k, std::vector<double>(k, 0.0));
        std::vector<Distribution> r(k);
        for (std::size_t i = 0; i < k; ++i) {
            a[i][i] = 1.0;
            for (const auto e : boost::make_iterator_range(boost::out_edges(vs[i], g))) {
                const auto t = boost::target(e, g);
                if (component[t] == c) {
                    a[i][index[t]] -= g[e].probability;
                } else {
                    assert(component[t] < c);
                    for (const auto &[u, p] : dist[t]) {
                        r[i][u] += g[e].probability * p;
                    }
                }
            }
        }
        // I - Q is a nonsingular M-matrix when the component has an exit, so no pivoting is needed.
        for (std::size_t i = 0; i < k; ++i) {
            assert(a[i][i] > 0.0);
            for (std::size_t j = i + 1; j < k; ++j) {
                const double f = a[j][i] / a[i][i];
                if (f == 0.0) {
                    continue;
                }
                for (std::size_t l = i; l < k; ++l) {
                    a[j][l] -= f * a[i][l];
                }
                for (const auto &[u, p] : r[i]) {
                    r[j][u] -= f * p;
                }
            }
        }
        for (std::size_t i = k; i-- > 0;) {
            for (std::size_t j = i + 1; j < k; ++j) {
                for (const auto &[u, p] : dist[vs[j]]) {
                    r[i][u] -= a[i][j] * p;
                }
            }
            for (auto &[u, p] : r[i]) {
                p /= a[i][i];
            }
            dist[vs[i]] = std::move(r[i]);
        }
    }
    return dist;
}

/// Distribution over the player vertices reached by the edge source -> successor (empty for a probabilistic source),
/// given the result of get_probabilistic_distributions.
inline const Distribution &get_reachable_through_probabilistic(const Graph &g, const std::vector<Distribution> &dist,
                                                               Vertex source, Vertex successor) {
    static const Distribution none;
    return g[source].player == -1 ? none : dist[successor];
}

} // namespace graph
} // namespace stochastic_discounted
} // namespace ggg
