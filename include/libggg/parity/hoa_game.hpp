#pragma once

#include "libggg/arena/round_arena.hpp"
#include "libggg/arena/round_game.hpp"
#include "libggg/parity/hoa.hpp"
#include <bit>
#include <cassert>
#include <cstddef>
#include <cstdint>
#include <functional>
#include <map>
#include <set>
#include <string>
#include <utility>
#include <vector>
#include <sylvan_obj.hpp>

namespace ggg {
namespace parity {
namespace hoa {

/**
 * @brief Build the game of @p automaton as an arena::RoundGame, without listing states or letters
 *
 * Per round the environment picks the uncontrollable APs u, the controller
 * the controllable APs c, and the automaton takes the edge whose label
 * holds. The state of the round arena is x = [r | q] (most significant
 * first): the automaton state q and the priority r (priority()) of the edge
 * that led to q. Marks are on edges (a state's marks count for all its
 * edges, as its label does), so carrying r keeps the priorities vertex
 * labels: the largest priority seen infinitely often is that of the edges
 * taken infinitely often. A round sets each bit of q and r to the BDD over
 * (q, u, c) of the edges whose target or priority has that bit set, built
 * as a decision tree on the q bits so that few BDDs are alive at once.
 *
 * BDD variables: x, then u, as arena::RoundArena::Layout lays them out
 * (state first: much smaller BDDs than inputs first on SYNTCOMP's
 * automata), and the controllable APs on the odd variables 1, 3, ...
 *
 * ### Complexity
 * O(E + S) BDD operations for E edges and S states: per edge, its label
 * and a union per bit of the target and priority; per state and bit, one
 * if-then-else on a state bit. Solve it with arena::initial_winner(): the
 * start state's winner, 0 if and only if the controller wins (realizable).
 *
 * @param automaton Must pass GameValidator.
 * @throws graphs::GraphValidationError if the automaton is not deterministic or not complete: two edges of a state
 *         whose labels overlap, or a letter that no edge of a state reads.
 */
inline arena::RoundGame make_game(const Automaton &automaton) {
    using arena::RoundArena;
    using sylvan::Bdd;
    const auto condition = parity_condition(automaton);
    assert(condition.has_value() && "make_game: the automaton must pass GameValidator");
    const Parity parity = *condition;
    const auto num_states = static_cast<std::uint32_t>(automaton.states.size());

    std::set<int> used; // priorities of the edges
    for (const auto &state : automaton.states) {
        for (const auto &edge : state.edges) {
            auto marks = edge.marks;
            marks.insert(marks.end(), state.marks.begin(), state.marks.end());
            used.insert(priority(parity, automaton.num_sets, marks));
        }
    }
    const std::uint32_t r_bits = std::bit_width(static_cast<unsigned>(used.empty() ? 0 : *used.rbegin()));
    const std::uint32_t q_bits = std::bit_width(num_states > 0 ? num_states - 1 : 0);
    const std::uint32_t q_first = r_bits; // state bits: r, then q
    std::uint32_t num_u = 0;
    for (unsigned ap = 0; ap < automaton.num_aps; ++ap) {
        num_u += automaton.controllable[ap] ? 0 : 1;
    }
    const RoundArena::Layout layout{num_u, r_bits + q_bits, false};
    std::vector<std::uint32_t> ap_variable(automaton.num_aps), c_variables;
    for (unsigned ap = 0, u = 0; ap < automaton.num_aps; ++ap) {
        if (automaton.controllable[ap]) {
            ap_variable[ap] = (2 * static_cast<std::uint32_t>(c_variables.size())) + 1;
            c_variables.push_back(ap_variable[ap]);
        } else {
            ap_variable[ap] = layout.u_variable(u++);
        }
    }
    const auto variable = [&](std::uint32_t bit) { return Bdd::bddVar(layout.x_variable(bit)); };
    // The states whose bits first .. first + width - 1 (most significant first) hold value.
    const auto field = [&](std::uint32_t first, std::uint32_t width, std::uint64_t value) {
        return arena::cube(value, width, [&](std::uint32_t k) { return layout.x_variable(first + k); });
    };
    // Bit k, most significant first, of the width-bit value.
    const auto bit_of = [](std::uint64_t value, std::uint32_t width, std::uint32_t k) {
        return ((value >> (width - 1 - k)) & 1U) != 0;
    };

    // Labels are built per use, not per node: Sylvan's garbage collector spawns a task per live Bdd, so millions of
    // them (one per label node or per state) overflow Lace's task deque.
    const std::function<Bdd(std::size_t)> label_bdd = [&](std::size_t i) {
        const auto &node = automaton.nodes[i];
        using Op = Automaton::Node::Op;
        switch (node.op) {
        case Op::True:
            return Bdd::bddOne();
        case Op::False:
            return Bdd::bddZero();
        case Op::Ap:
            return Bdd::bddVar(ap_variable[node.ap]);
        case Op::Not:
            return !label_bdd(node.left);
        case Op::And:
            return label_bdd(node.left) * label_bdd(node.right);
        case Op::Or:
            return label_bdd(node.left) + label_bdd(node.right);
        }
        return Bdd::bddZero();
    };

    // next[k]: the new value of q bit k, then of r bit k - q_bits, over (q, u, c). Built as a decision tree on the
    // q bits, states [first, first + 2^level) per call, so that only O(q_bits) sets of them are alive at a time.
    const std::uint32_t num_next = q_bits + r_bits;
    const std::function<std::vector<Bdd>(std::uint32_t, std::uint32_t)> next_of = [&](std::uint32_t first,
                                                                                      std::uint32_t level) {
        std::vector<Bdd> next(num_next, Bdd::bddZero());
        if (first >= num_states) {
            return next;
        }
        if (level > 0) {
            next = next_of(first, level - 1);
            const auto high = next_of(first + (1U << (level - 1)), level - 1);
            const auto bit = variable(q_first + q_bits - level);
            for (std::uint32_t k = 0; k < num_next; ++k) {
                next[k] = bit.Ite(high[k], next[k]);
            }
            return next;
        }
        const auto &state = automaton.states[first];
        auto covered = Bdd::bddZero();
        for (const auto &edge : state.edges) {
            const auto label = label_bdd(edge.label != Automaton::NoLabel ? edge.label : state.label);
            if (!(covered * label).isZero()) {
                throw graphs::GraphValidationError("HOA game: not deterministic, state " + std::to_string(first));
            }
            covered += label;
            auto marks = edge.marks;
            marks.insert(marks.end(), state.marks.begin(), state.marks.end());
            const auto r = static_cast<unsigned>(priority(parity, automaton.num_sets, marks));
            for (std::uint32_t k = 0; k < num_next; ++k) {
                if (k < q_bits ? bit_of(edge.target, q_bits, k) : bit_of(r, r_bits, k - q_bits)) {
                    next[k] += label;
                }
            }
        }
        if (!covered.isOne()) {
            throw graphs::GraphValidationError("HOA game: not complete, state " + std::to_string(first));
        }
        return next;
    };
    const auto next = next_of(0, q_bits);

    // q < States, by comparing from the least significant bit up.
    auto q_valid = Bdd::bddZero();
    for (std::uint32_t k = q_bits; k-- > 0;) {
        const auto x = variable(q_first + k);
        q_valid = bit_of(num_states, q_bits, k) ? !x + q_valid : !x * q_valid;
    }
    // If States is 2^q_bits (a power of two, or 1 with q_bits = 0), its q_bits low bits are 0 and the comparison
    // above says q < 0; every q is valid instead.
    q_valid = num_states >= (std::uint64_t{1} << q_bits) ? Bdd::bddOne() : q_valid;
    auto r_valid = Bdd::bddZero();
    for (const int r : used) {
        r_valid += field(0, r_bits, r);
    }

    sylvan::BddMap take_edge; // not BddMap(key, value): Sylvan 1.11 does not protect that one from GC
    for (std::uint32_t k = 0; k < num_next; ++k) {
        take_edge.put(layout.x_variable(k < q_bits ? q_first + k : k - q_bits), next[k]);
    }
    RoundArena game(layout, q_valid * r_valid, take_edge, sylvan::BddSet::fromVector(c_variables));

    std::map<int, arena::BddSet> priorities;
    for (const int r : used) {
        priorities.emplace(r, game.positions(field(0, r_bits, r)));
    }
    // The initial vertex: the start state, any priority (it is seen once), where its round starts.
    auto initial = game.environment_positions(field(q_first, q_bits, automaton.start.front()) *
                                              field(0, r_bits, used.empty() ? 0 : *used.begin()));
    return {std::move(game), std::move(priorities), std::move(initial)};
}

} // namespace hoa
} // namespace parity
} // namespace ggg
