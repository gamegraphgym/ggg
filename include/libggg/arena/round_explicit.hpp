#pragma once

#include "libggg/arena/round_game.hpp"
#include "libggg/parity/graph.hpp"
#include <algorithm>
#include <cstdint>
#include <deque>
#include <map>
#include <set>
#include <stdexcept>
#include <string>
#include <unordered_map>
#include <vector>
#include <sylvan_obj.hpp>

namespace ggg {
namespace arena {

/**
 * @brief The explicit parity game of the rounds of @p game reachable from its initial vertices
 *
 * - One vertex per reachable state x, the environment's position: player 1, named "s<x>" (x's bits as a number,
 *   state bit 0 most significant), with x's priority.
 * - One vertex per distinct set of next states that an environment choice u leaves to the controller: the
 *   controller's position, player 0, named "c<n>", moving to each of those states. Choices with the same set share
 *   a vertex, also across states.
 * - A vertex "init" of player 0 that moves to the initial states, so that player 0 wins it if and only if it wins
 *   one of them, as initial_winner() reports.
 *
 * Controller vertices and "init" have the smallest priority of the game: every cycle passes through a state's
 * vertex, so under max-parity they never decide a play. A state's priority is read at its environment position:
 * RoundArena's labels are shared by both positions of a round. Must run inside SylvanSession::run().
 *
 * Per state x, the next states form the relation T(u, c, y) = AND_i (y_i <-> σ_i(x, u, c)) over fresh variables y
 * placed after all others; in ∃c. T, each node first reached below the u variables is the set of next states of
 * the choices u that lead to it, read off its y paths.
 *
 * Time: per reachable state, one cofactor and one conjunction per state bit and a quantification of c, each
 * polynomial in the sizes of the BDDs, plus one step per node above the y variables and per next state. The number
 * of reachable states can be exponential in the number of state bits.
 *
 * @throws std::length_error if the game has more than 64 state bits.
 * @throws std::invalid_argument if the game has no priorities, or an initial vertex that is a controller position.
 * @throws std::logic_error if a reachable state has no priority.
 */
inline parity::graph::Graph expand(const RoundGame &game) {
    using parity::graph::Vertex;
    using sylvan::Bdd;
    const auto &layout = game.arena.layout();
    if (layout.x_bits > 64) {
        throw std::length_error("expand: more than 64 state bits");
    }
    if (game.priorities.empty()) {
        throw std::invalid_argument("expand: the game has no priorities");
    }
    const auto x_variable = [&layout](std::uint32_t i) { return layout.x_variable(i); };
    std::uint32_t y_base = layout.x_bits == 0 ? 0 : layout.x_variable(layout.x_bits - 1);
    if (layout.u_bits > 0) {
        y_base = std::max(y_base, layout.u_variable(layout.u_bits - 1));
    }
    for (auto set = game.arena.controllable(); !set.isEmpty(); set = set.Next()) {
        y_base = std::max(y_base, set.TopVar());
    }
    ++y_base;              // y_i is variable y_base + i, after every variable of the game
    std::vector<Bdd> next; // σ, with the identity for the bits it leaves out
    for (std::uint32_t i = 0; i < layout.x_bits; ++i) {
        next.push_back(Bdd::bddVar(layout.x_variable(i)).Compose(game.arena.next()));
    }
    auto environment = !Bdd::bddVar(0); // k = 0, u = 0: the environment's position
    for (std::uint32_t j = 0; j < layout.u_bits; ++j) {
        environment *= !Bdd::bddVar(layout.u_variable(j));
    }
    if (!(game.initial.bdd() * !environment).isZero()) {
        throw std::invalid_argument("expand: an initial vertex is a controller position");
    }
    const int lowest = game.priorities.begin()->first;
    const auto priority = [&](std::uint64_t x) {
        const auto position = environment * cube(x, layout.x_bits, x_variable);
        for (const auto &[value, set] : game.priorities) {
            if (set.bdd().Constrain(position).isOne()) { // for a cube, Constrain() is the exact cofactor
                return value;
            }
        }
        throw std::logic_error("expand: state " + std::to_string(x) + " has no priority");
    };

    parity::graph::Graph graph;
    std::unordered_map<std::uint64_t, Vertex> state_vertex;
    std::deque<std::uint64_t> unexpanded;
    const auto state = [&](std::uint64_t x) {
        const auto [it, added] = state_vertex.try_emplace(x);
        if (added) {
            it->second = parity::graph::add_vertex(graph, "s" + std::to_string(x), 1, priority(x));
            unexpanded.push_back(x);
        }
        return it->second;
    };
    // Calls found(y) for each assignment of y_base + i, ... that @p set holds (raw nodes: set's owner keeps them).
    const auto assignments = [&](auto &self, sylvan::BDD set, std::uint32_t i, std::uint64_t prefix,
                                 const auto &found) -> void {
        if (set == sylvan::sylvan_false) {
            return;
        }
        if (i == layout.x_bits) {
            found(prefix);
            return;
        }
        const bool tested = sylvan::sylvan_isnode(set) && sylvan::mtbdd_getvar(set) == y_base + i;
        self(self, tested ? sylvan::mtbdd_getlow(set) : set, i + 1, prefix << 1U, found);
        self(self, tested ? sylvan::mtbdd_gethigh(set) : set, i + 1, (prefix << 1U) | 1U, found);
    };

    // The initial states, written over y to reuse assignments().
    const auto init = parity::graph::add_vertex(graph, "init", 0, lowest);
    sylvan::BddMap x_to_y;
    for (std::uint32_t i = 0; i < layout.x_bits; ++i) {
        x_to_y.put(layout.x_variable(i), Bdd::bddVar(y_base + i));
    }
    const auto initial = game.initial.bdd().Constrain(environment).Compose(x_to_y);
    std::vector<std::uint64_t> initial_states;
    assignments(assignments, initial.GetBDD(), 0, 0, [&](std::uint64_t x) { initial_states.push_back(x); });
    for (const auto x : initial_states) {
        parity::graph::add_edge(graph, init, state(x), "");
    }

    std::map<std::vector<std::uint64_t>, Vertex> controller_vertex; // by its next states
    while (!unexpanded.empty()) {
        const std::uint64_t x = unexpanded.front();
        unexpanded.pop_front();
        const auto at_x = cube(x, layout.x_bits, x_variable);
        auto relation = Bdd::bddOne();
        for (std::uint32_t i = 0; i < layout.x_bits; ++i) {
            relation *= next[i].Constrain(at_x).Xnor(Bdd::bddVar(y_base + i));
        }
        const auto per_u = relation.ExistAbstract(game.arena.controllable());
        // The nodes first reached below the u variables, walked over raw nodes: per_u keeps them alive.
        std::vector<sylvan::BDD> choice_sets;
        std::set<sylvan::BDD> visited;
        const auto walk = [&](auto &self, sylvan::BDD node) -> void {
            if (!visited.insert(node).second) {
                return;
            }
            if (!sylvan::sylvan_isnode(node) || sylvan::mtbdd_getvar(node) >= y_base) {
                choice_sets.push_back(node);
                return;
            }
            self(self, sylvan::mtbdd_getlow(node));
            self(self, sylvan::mtbdd_gethigh(node));
        };
        walk(walk, per_u.GetBDD());
        std::set<Vertex> choices;
        for (const auto set : choice_sets) {
            std::vector<std::uint64_t> successors;
            assignments(assignments, set, 0, 0, [&](std::uint64_t y) { successors.push_back(y); });
            if (successors.empty()) {
                continue; // the u paths that reach false: none, as σ is a function
            }
            const auto [it, added] = controller_vertex.try_emplace(successors);
            if (added) {
                it->second =
                    parity::graph::add_vertex(graph, "c" + std::to_string(controller_vertex.size() - 1), 0, lowest);
                const Vertex controller = it->second;
                for (const auto y : successors) {
                    parity::graph::add_edge(graph, controller, state(y), "");
                }
            }
            choices.insert(it->second);
        }
        for (const auto choice : choices) {
            parity::graph::add_edge(graph, state_vertex.at(x), choice, "");
        }
    }
    return graph;
}

} // namespace arena
} // namespace ggg
