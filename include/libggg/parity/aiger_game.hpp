#pragma once

#include "libggg/arena/round_arena.hpp"
#include "libggg/arena/round_game.hpp"
#include "libggg/parity/aiger.hpp"
#include <cstddef>
#include <cstdint>
#include <set>
#include <unordered_map>
#include <utility>
#include <vector>
#include <sylvan_obj.hpp>

namespace ggg {
namespace parity {
namespace aiger {

/// The inputs and latches of a circuit, as indices into Circuit::inputs and Circuit::latches, in a static BDD variable order.
struct VariableOrder {
    std::vector<std::size_t> inputs, latches;
};

/**
 * @brief A static BDD variable order: inputs and latches in the order a depth-first search first meets them
 *
 * The search starts from bad, then from the next-state function of each
 * latch it has met, in that order; it reads an AND gate's first operand
 * before its second. Inputs and latches it never meets follow in file
 * order. Variables that feed the same gates end up close, which keeps BDDs
 * small where the file order is poor (e.g. the adders of SYNTCOMP, whose
 * operands come in blocks a_0..a_n, b_0..b_n). O(I + L + A).
 */
inline VariableOrder variable_order(const Circuit &circuit) {
    std::unordered_map<unsigned, std::size_t> input, latch, gate; // AIGER variable -> index
    for (std::size_t i = 0; i < circuit.inputs.size(); ++i) {
        input.emplace(circuit.inputs[i].literal / 2, i);
    }
    for (std::size_t l = 0; l < circuit.latches.size(); ++l) {
        latch.emplace(circuit.latches[l].literal / 2, l);
    }
    for (std::size_t a = 0; a < circuit.ands.size(); ++a) {
        gate.emplace(circuit.ands[a].lhs / 2, a);
    }
    VariableOrder order;
    std::vector<bool> input_met(circuit.inputs.size()), latch_met(circuit.latches.size());
    std::set<unsigned> visited;
    std::vector<unsigned> roots{circuit.outputs.at(0) / 2}, stack;
    for (std::size_t r = 0; r < roots.size(); ++r) { // roots grows with the next-state functions of the latches met
        stack.push_back(roots[r]);
        while (!stack.empty()) {
            const unsigned variable = stack.back();
            stack.pop_back();
            if (variable == 0 || !visited.insert(variable).second) {
                continue;
            }
            if (const auto it = gate.find(variable); it != gate.end()) {
                stack.push_back(circuit.ands[it->second].rhs1 / 2); // popped after the first operand's cone
                stack.push_back(circuit.ands[it->second].rhs0 / 2);
            } else if (const auto i = input.find(variable); i != input.end()) {
                order.inputs.push_back(i->second);
                input_met[i->second] = true;
            } else if (const auto l = latch.find(variable); l != latch.end()) {
                order.latches.push_back(l->second);
                latch_met[l->second] = true;
                roots.push_back(circuit.latches[l->second].next / 2);
            }
        }
    }
    for (std::size_t i = 0; i < input_met.size(); ++i) {
        if (!input_met[i]) {
            order.inputs.push_back(i);
        }
    }
    for (std::size_t l = 0; l < latch_met.size(); ++l) {
        if (!latch_met[l]) {
            order.latches.push_back(l);
        }
    }
    return order;
}

/**
 * @brief Build the SYNTCOMP safety game of @p circuit as an arena::RoundArena, without listing states
 *
 * The state is the latches and a sink bit s. Per round the environment
 * picks the uncontrollable inputs, the controller the controllable ones,
 * the latches take their next values f and s becomes s ∨ bad: once bad
 * has been 1, s stays 1. Priority 1 (the controller loses) iff s. The
 * functions f and bad are built once from the AND gates.
 *
 * BDD variables, in variable_order(): the uncontrollable inputs on the
 * variables arena::RoundArena::Layout gives them, inputs first (far smaller
 * BDDs than state first on SYNTCOMP's circuits); each controllable input on
 * the first free odd variable after the last uncontrollable input before it
 * in that order; then s and the latches.
 *
 * ### Complexity
 * One BDD operation per AND gate, plus O((I + L) log I + A) for I inputs,
 * L latches and A AND gates.
 *
 * @param circuit Must pass SafetyGameValidator.
 */
inline arena::RoundGame make_game(const Circuit &circuit) {
    using sylvan::Bdd;
    const auto order = variable_order(circuit);
    std::uint32_t num_u = 0;
    for (const auto &input : circuit.inputs) {
        num_u += input.controllable() ? 0 : 1;
    }
    const auto num_latches = static_cast<std::uint32_t>(circuit.latches.size());
    const arena::RoundArena::Layout layout{num_u, 1 + num_latches, true};
    const auto state = [&](std::uint32_t i) { return Bdd::bddVar(layout.x_variable(i)); };

    std::unordered_map<unsigned, Bdd> value; // of each AIGER variable
    std::set<std::uint32_t> controllable;    // their variables
    std::uint32_t u = 0;
    for (const std::size_t i : order.inputs) {
        std::uint32_t variable = 0;
        if (circuit.inputs[i].controllable()) {
            variable = u == 0 ? 1 : layout.u_variable(u - 1) + 1;
            while (!controllable.insert(variable).second) {
                variable += 2;
            }
        } else {
            variable = layout.u_variable(u++);
        }
        value.emplace(circuit.inputs[i].literal / 2, Bdd::bddVar(variable));
    }
    std::vector<std::uint32_t> bit(num_latches); // state bit of each latch
    for (std::uint32_t k = 0; k < num_latches; ++k) {
        bit[order.latches[k]] = 1 + k;
    }
    for (std::uint32_t l = 0; l < num_latches; ++l) {
        value.emplace(circuit.latches[l].literal / 2, state(bit[l]));
    }
    const auto literal = [&value](unsigned lit) {
        const Bdd bdd = lit < 2 ? Bdd::bddZero() : value.at(lit / 2);
        return lit % 2 == 0 ? bdd : !bdd;
    };
    for (const auto &gate : circuit.ands) {
        value.emplace(gate.lhs / 2, literal(gate.rhs0) * literal(gate.rhs1));
    }
    const auto sink = state(0);
    sylvan::BddMap next; // not BddMap(key, value): Sylvan 1.11 does not protect that one from garbage collection
    next.put(layout.x_variable(0), sink + literal(circuit.outputs.at(0)));
    auto initial = !sink;
    for (std::uint32_t l = 0; l < num_latches; ++l) {
        next.put(layout.x_variable(bit[l]), literal(circuit.latches[l].next));
        initial *= circuit.latches[l].reset == 1 ? state(bit[l]) : !state(bit[l]);
    }

    arena::RoundArena game(layout, Bdd::bddOne(), std::move(next), sylvan::BddSet::fromVector(std::vector<std::uint32_t>(controllable.begin(), controllable.end())));
    std::map<int, arena::BddSet> priorities;
    priorities.emplace(0, game.positions(!sink));
    priorities.emplace(1, game.positions(sink));
    auto start = game.environment_positions(initial);
    return {std::move(game), std::move(priorities), std::move(start)};
}

} // namespace aiger
} // namespace parity
} // namespace ggg
