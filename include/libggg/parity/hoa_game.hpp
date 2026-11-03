#pragma once

#include "libggg/arena/round_arena.hpp"
#include "libggg/arena/round_game.hpp"
#include "libggg/parity/hoa.hpp"
#include <algorithm>
#include <bit>
#include <cassert>
#include <cstddef>
#include <cstdint>
#include <functional>
#include <map>
#include <set>
#include <string>
#include <unordered_map>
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
 * as a decision tree on the q bits so that few BDDs are alive at once;
 * per state, the edges' unions are built as a decision tree on the bits of
 * their [target | priority], shared by the bits.
 *
 * BDD variables: x, then u, as arena::RoundArena::Layout lays them out
 * (state first: much smaller BDDs than inputs first on SYNTCOMP's
 * automata), and the controllable APs on the odd variables 1, 3, ...
 *
 * ### Complexity
 * O(E + S) BDD operations for E edges and S states: per distinct label,
 * its BDD (once); per edge and bit of the target and priority, at most a
 * union and a disjointness check (one per branch of the state's decision
 * tree: far fewer when the targets share leading bits); per state and
 * bit, one if-then-else on a state bit. Solve it with arena::initial_winner(): the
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
    // Labels repeat across states (the parser gives equal label texts one root), so each root's BDD is built once.
    // shortcut: at most 2^16 cached at a time (each live Bdd costs the garbage collector a task); cleared when full.
    std::unordered_map<std::size_t, Bdd> labels;
    const auto cached_label = [&](std::size_t root) {
        if (const auto it = labels.find(root); it != labels.end()) {
            return it->second;
        }
        if (labels.size() >= (std::size_t{1} << 16)) {
            labels.clear();
        }
        return labels.emplace(root, label_bdd(root)).first->second;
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
        // The state's edges as (value, label): value = [target | priority], the new values of the next bits.
        std::vector<std::pair<std::uint64_t, std::size_t>> edges;
        edges.reserve(state.edges.size());
        for (const auto &edge : state.edges) {
            auto marks = edge.marks;
            marks.insert(marks.end(), state.marks.begin(), state.marks.end());
            const auto r = static_cast<std::uint64_t>(priority(parity, automaton.num_sets, marks));
            edges.emplace_back((std::uint64_t{edge.target} << r_bits) | r,
                               edge.label != Automaton::NoLabel ? edge.label : state.label);
        }
        std::sort(edges.begin(), edges.end());
        const auto not_deterministic = [&] {
            throw graphs::GraphValidationError("HOA game: not deterministic, state " + std::to_string(first));
        };
        // A decision tree on the bits of the values: the union of the labels of edges [lo, hi), whose values agree
        // on their first k bits, having added to next[j], j >= k, the union of those whose value has bit j set. Far
        // fewer unions than one per edge and set bit when the targets share their leading bits.
        const std::function<Bdd(std::size_t, std::size_t, std::uint32_t)> tree = [&](std::size_t lo, std::size_t hi,
                                                                                     std::uint32_t k) {
            if (k == num_next) { // all of them have the same value
                auto all = Bdd::bddZero();
                for (std::size_t i = lo; i < hi; ++i) {
                    const auto label = cached_label(edges[i].second);
                    if (!(all * label).isZero()) {
                        not_deterministic();
                    }
                    all += label;
                }
                return all;
            }
            const auto split = std::partition_point(edges.begin() + static_cast<std::ptrdiff_t>(lo),
                                                    edges.begin() + static_cast<std::ptrdiff_t>(hi),
                                                    [&](const auto &e) { return !bit_of(e.first, num_next, k); });
            const auto mid = static_cast<std::size_t>(split - edges.begin());
            const auto low = lo < mid ? tree(lo, mid, k + 1) : Bdd::bddZero();
            if (mid == hi) {
                return low;
            }
            const auto high = tree(mid, hi, k + 1);
            next[k] += high;
            if (!(low * high).isZero()) {
                not_deterministic();
            }
            return low + high;
        };
        if (!tree(0, edges.size(), 0).isOne()) {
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
