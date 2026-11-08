#pragma once

#include "libggg/arena/arena.hpp"
#include "libggg/arena/symbolic_arena.hpp"
#include <cassert>
#include <cstddef>
#include <cstdint>
#include <limits>
#include <utility>
#include <sylvan_obj.hpp>

namespace ggg {
namespace arena {

/**
 * @brief Game arena of rounds on BDDs (Sylvan): the environment picks inputs u, the controller inputs c, then the state x is updated
 *
 * A symbolic backend of the Arena concept, without a transition relation,
 * for games given by transition functions (circuits, automata read on
 * input letters). The state is a valuation x of the state bits, within a
 * set of valid states. In a round from x, the environment (player 1) picks
 * the uncontrollable inputs u, then the controller (player 0) the
 * controllable inputs c, and the play moves to x' = σ(x, u, c): state bit i
 * becomes a BDD σ_i over the state and input variables (bits that σ leaves
 * out keep their value).
 *
 * A round has two positions, and both are vertices: the environment's x
 * and the controller's (x, u). Subgames (cpre's within) must be able to
 * hold some controller positions of a state and not others: Zielonka's
 * algorithm drops, from the complement of player 0's attractor, the u that
 * let the controller into the attractor, but keeps them in the complement
 * of player 1's. Sets of states alone cannot tell these apart, and cpre over
 * whole rounds on them gives wrong winning regions on parity games with
 * more than two priorities (one vertex per round is only sound for safety
 * games: two priorities, no nested subgames). The arena is thus
 * ExplicitArena's on the round
 * spelled out, with the same cpre:
 * - the controller position (x, u), owned by player 0, moves to σ(x, u, c)
 *   for each c: cpre substitutes σ for the state bits (Sylvan's Compose)
 *   and quantifies c;
 * - the environment position x, owned by player 1, moves to (x, u) for each
 *   u: cpre quantifies u.
 *
 * Vertex ids have the bits [k | u | x] or [k | x | u] (Layout), most
 * significant first, encoded as in BddSet (bit i is BDD variable 2i): k is
 * variable 0, uncontrollable input j is variable Layout::u_variable(j),
 * state bit i Layout::x_variable(i). k = 1 for controller positions;
 * environment positions have k = 0 and u = 0. Controllable inputs may use
 * any other variables, e.g. odd ones.
 * Labels are sets over the state variables, shared by both positions of a
 * round, e.g. one per value for max_label().
 *
 * No moves: the arena is not a StrategyArena, so solvers take NoStrategy and
 * compute winning regions only. All methods must run inside
 * SylvanSession::run(), and the arena must not outlive that call.
 *
 * ### Complexity
 * Construction O(U) for U uncontrollable inputs. cpre: one substitution (two
 * for player 1 in a subgame) and a few quantifications and conjunctions,
 * polynomial in the sizes of the BDDs involved, not in the number of
 * vertices. compute_attractor() takes one substitution per round.
 */
class RoundArena {
  public:
    using Set = BddSet;

    /**
     * @brief The BDD variables of the U uncontrollable inputs and the X state bits, after k
     *
     * The variable order is the caller's choice, as the better one depends on
     * the game: on SYNTCOMP's games, AIGER circuits need far smaller BDDs with
     * the inputs first, HOA automata with the state first.
     */
    struct Layout {
        std::uint32_t u_bits, x_bits;
        bool inputs_first; ///< Vertex bits [k | u | x] if true, [k | x | u] if false.
        /// The BDD variable of uncontrollable input @p j.
        std::uint32_t u_variable(std::uint32_t j) const { return 2 * (1 + j + (inputs_first ? 0 : x_bits)); }
        /// The BDD variable of state bit @p i (0 = most significant).
        std::uint32_t x_variable(std::uint32_t i) const { return 2 * (1 + i + (inputs_first ? u_bits : 0)); }
    };

    /**
     * @param layout       The variables of u and x; num_vertices() is 2^(1 + U + X), at most SIZE_MAX.
     * @param states       The valid states, over the state variables; σ must map them into themselves for all inputs.
     * @param next         σ: layout.x_variable(i) -> the new value of state bit i, over the state and input variables.
     * @param controllable The controllable inputs' variables: other than k, u and the state variables.
     */
    RoundArena(const Layout &layout, const sylvan::Bdd &states, sylvan::BddMap next, sylvan::BddSet controllable)
        : bits_(1 + layout.u_bits + layout.x_bits), next_(std::move(next)), controllable_(std::move(controllable)),
          kind_(sylvan::Bdd::bddVar(0)), u_(detail::variable_cube(layout.u_variable(0), layout.u_bits, 2)),
          ku_(kind_ * detail::variable_cube(layout.u_variable(0), layout.u_bits, 2)), layout_(layout) {
        environment_ = !kind_;
        for (std::uint32_t j = 0; j < layout.u_bits; ++j) {
            environment_ *= !sylvan::Bdd::bddVar(layout.u_variable(j));
        }
        full_ = states * (kind_ + environment_);
        assert((states * !states.Compose(next_)).isZero());
    }

    std::size_t num_vertices() const {
        return bits_ < std::numeric_limits<std::size_t>::digits ? std::size_t{1} << bits_
                                                                : std::numeric_limits<std::size_t>::max();
    }
    Set empty_set() const { return {sylvan::Bdd::bddZero(), bits_}; }
    Set full_set() const { return {full_, bits_}; }
    /// The layout of the vertex ids, as given to the constructor.
    const Layout &layout() const { return layout_; }
    /// σ, as given to the constructor.
    const sylvan::BddMap &next() const { return next_; }
    /// The controllable inputs' variables, as given to the constructor.
    const sylvan::BddSet &controllable() const { return controllable_; }
    /// Both positions of the valid states among @p states (over the state variables), e.g. for a label.
    Set positions(const sylvan::Bdd &states) const { return {full_ * states, bits_}; }
    /// The environment positions of the valid states among @p states, where their rounds start.
    Set environment_positions(const sylvan::Bdd &states) const { return {full_ * environment_ * states, bits_}; }

    /**
     * @brief Controllable predecessors: the vertices of @p within from which @p player forces the next vertex into @p x
     *
     * As ExplicitArena::cpre() on the round spelled out (see the class): a
     * @p player position of @p within with a move into @p x, and any other
     * position of @p within with a move into @p x and none into @p within
     * outside @p x. In the whole arena, the controller positions are
     * ∃c. X[x ← σ] for player 0 and ∀c. X[x ← σ] for player 1, the
     * environment positions ∀u. X(x, u) for player 0 and ∃u. X(x, u) for player 1.
     *
     * @param x Must be a subset of @p within.
     */
    Set cpre(int player, const Set &x, const Set &within) const {
        assert(player == 0 || player == 1);
        const auto controller = controller_cpre(player, environment_part(x.bdd()), into_within(player, within));
        const auto environment = environment_cpre(player, controller_part(x.bdd()), within);
        return {within.bdd() * ((kind_ * controller) + (environment_ * environment)), bits_};
    }

    /**
     * @brief Attractor of @p target for @p player within @p within, a round per step
     *
     * The set of the generic compute_attractor() (attractor.hpp), which takes two
     * cpre steps per round, each substituting σ into the whole attractor so
     * far. Here each step adds the controller positions attracted by the
     * environment positions so far, then the environment positions attracted
     * by the controller positions so far: one substitution per round (and,
     * for player 1 in a subgame, one per call for the moves that stay in
     * @p within). The generic compute_attractor() calls it for this arena.
     *
     * @param target Must be a subset of @p within.
     */
    Set compute_attractor(const Set &target, int player, const Set &within) const {
        assert(player == 0 || player == 1);
        const auto inside = into_within(player, within);
        auto result = target.bdd();
        for (;;) {
            auto grown = result + (within.bdd() * kind_ * controller_cpre(player, environment_part(result), inside));
            grown += within.bdd() * environment_ * environment_cpre(player, controller_part(grown), within);
            if (grown == result) {
                return {result, bits_};
            }
            result = std::move(grown);
        }
    }

  private:
    /**
     * The controller positions (x, u) from which @p player forces the next environment position into @p x (over
     * the state variables). @p inside: into_within(player, within).
     */
    sylvan::Bdd controller_cpre(int player, const sylvan::Bdd &x, const sylvan::Bdd &inside) const {
        const auto next_in_x = x.Compose(next_); // over (x, u, c)
        if (player == 0) {
            return next_in_x.ExistAbstract(controllable_);
        }
        if (inside.isOne()) {
            return next_in_x.UnivAbstract(controllable_);
        }
        return next_in_x.ExistAbstract(controllable_) * !inside.AndAbstract(!next_in_x, controllable_);
    }

    /// For player 1: the moves (x, u, c) of controller positions into @p within; true if no move leaves it, or for player 0.
    sylvan::Bdd into_within(int player, const Set &within) const {
        return player == 0 || within.bdd() == full_ ? sylvan::Bdd::bddOne()
                                                    : environment_part(within.bdd()).Compose(next_);
    }

    /// The environment positions x from which @p player forces the controller position into @p x (over (x, u)).
    sylvan::Bdd environment_cpre(int player, const sylvan::Bdd &x, const Set &within) const {
        if (player == 1) {
            return x.ExistAbstract(u_);
        }
        if (within.bdd() == full_) {
            return x.UnivAbstract(u_);
        }
        const auto escapes = controller_part(within.bdd()) * !x;
        return x.ExistAbstract(u_) * !escapes.ExistAbstract(u_);
    }

    /// The environment positions of @p set, over the state variables.
    sylvan::Bdd environment_part(const sylvan::Bdd &set) const { return set.AndAbstract(environment_, ku_); }
    /// The controller positions of @p set, over the u and state variables.
    sylvan::Bdd controller_part(const sylvan::Bdd &set) const {
        return set.AndAbstract(kind_, sylvan::BddSet(kind_));
    }

    std::uint32_t bits_;
    sylvan::Bdd full_;
    sylvan::BddMap next_;
    sylvan::BddSet controllable_;
    sylvan::Bdd kind_;        // k: the controller positions
    sylvan::Bdd environment_; // ¬k ∧ u = 0: the environment positions
    sylvan::BddSet u_, ku_;   // the variables of u, and of k and u
    Layout layout_;
};

static_assert(Arena<RoundArena>);

/**
 * @brief The cube of @p value over @p width variables, most significant first: bit k on variable(k)
 *
 * For the sets and functions of a RoundArena's builder, e.g. a state or a
 * field of the state bits. O(width).
 */
template <typename Variable>
sylvan::Bdd cube(std::uint64_t value, std::uint32_t width, const Variable &variable) {
    auto result = sylvan::Bdd::bddOne();
    for (std::uint32_t k = width; k-- > 0;) { // bottom-up when variable() increases, so each step adds a node on top
        const auto bit = sylvan::Bdd::bddVar(variable(k));
        result *= ((value >> (width - 1 - k)) & 1U) != 0 ? bit : !bit;
    }
    return result;
}

} // namespace arena
} // namespace ggg
