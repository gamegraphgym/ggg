#pragma once

#include "libggg/arena/arena.hpp"
#include "libggg/arena/vertex_set.hpp"
#include <algorithm>
#include <bit>
#include <cassert>
#include <cstddef>
#include <cstdint>
#include <utility>
#include <vector>
#include <sylvan_obj.hpp>

namespace ggg {
namespace arena {

namespace detail {

/// BDD variable of bit @p bit (0 = most significant) of a vertex id: current-state ids use even, next-state ids odd variables.
inline std::uint32_t bdd_variable(std::uint32_t bit, bool next) { return (2 * bit) + (next ? 1 : 0); }

/// The cube of id @p v over @p bits bits, in current-state or next-state variables. O(bits).
inline sylvan::Bdd vertex_cube(Vertex v, std::uint32_t bits, bool next) {
    auto cube = sylvan::Bdd::bddOne();
    for (std::uint32_t bit = bits; bit-- > 0;) { // bottom-up, so each step adds one node on top
        const auto variable = sylvan::Bdd::bddVar(bdd_variable(bit, next));
        cube = (((v >> (bits - 1 - bit)) & 1U) != 0 ? variable : !variable) * cube;
    }
    return cube;
}

/// The cube of the @p count variables first, first + 1, ... (as a set of variables). O(count).
inline sylvan::Bdd variable_cube(std::uint32_t first, std::uint32_t count, std::uint32_t step) {
    auto cube = sylvan::Bdd::bddOne();
    for (std::uint32_t k = count; k-- > 0;) {
        cube = sylvan::Bdd::bddVar(first + (k * step)) * cube;
    }
    return cube;
}

/// Call @p f(values) for each satisfying assignment of @p bdd over the variables of @p cube, in increasing order.
template <typename F>
void for_each_assignment(const sylvan::Bdd &bdd, const sylvan::Bdd &cube, std::size_t num_variables, F &&f) {
    std::vector<std::uint8_t> values(num_variables);
    for (auto leaf = sylvan::mtbdd_enum_all_first(bdd.GetBDD(), cube.GetBDD(), values.data(), nullptr);
         leaf != sylvan::mtbdd_false;
         leaf = sylvan::mtbdd_enum_all_next(bdd.GetBDD(), cube.GetBDD(), values.data(), nullptr)) {
        f(values);
    }
}

/**
 * @brief A union of BDDs added one at a time, combined as a balanced tree of pairwise unions
 *
 * Like a binary counter, level k holds the union of 2^k consecutive inputs
 * or is empty (false), so k added BDDs keep only O(log k) partial unions alive.
 * Sylvan's garbage collection spawns a Lace task per live sylvan::Bdd, so
 * keeping one BDD per vertex alive overflows Lace's task deque on large games.
 */
class BalancedUnion {
  public:
    void add(sylvan::Bdd bdd) {
        for (auto &level : levels_) {
            if (level.isZero()) {
                level = std::move(bdd);
                return;
            }
            bdd = level + bdd;
            level = sylvan::Bdd::bddZero();
        }
        levels_.emplace_back(std::move(bdd));
    }

    /// The union of all BDDs added so far.
    sylvan::Bdd result() const {
        auto result = sylvan::Bdd::bddZero();
        for (const auto &level : levels_) {
            result = level + result;
        }
        return result;
    }

  private:
    std::vector<sylvan::Bdd> levels_;
};

/// The vertex id whose bits are values[first], values[first + step], ... (most significant first).
inline Vertex decode(const std::vector<std::uint8_t> &values, std::uint32_t bits, std::uint32_t first,
                     std::uint32_t step) {
    Vertex v = 0;
    for (std::uint32_t bit = 0; bit < bits; ++bit) {
        v = (v << 1) | values[first + (bit * step)];
    }
    return v;
}

} // namespace detail

/**
 * @brief A set of vertices of a BDD backend: a BDD over the current-state variables of b-bit vertex ids
 *
 * Bit i of a vertex id (0 = most significant) is variable 2i (see
 * detail::bdd_variable()). The set type of SymbolicArena, public so that
 * any BDD backend can build its sets from BDDs it computes and read them
 * back with bdd(); a backend keeps its sets within its valid vertices.
 * Must be used inside SylvanSession::run().
 */
class BddSet {
  public:
    /// The vertices satisfying @p bdd, a predicate over the current-state variables of @p bits-bit ids.
    BddSet(sylvan::Bdd bdd, std::uint32_t bits) : bdd_(std::move(bdd)), bits_(bits) {}

    /// Add vertex @p v. O(b).
    void insert(Vertex v) { bdd_ += detail::vertex_cube(v, bits_, false); }
    BddSet &operator|=(const BddSet &other) {
        bdd_ += other.bdd_;
        return *this;
    }
    BddSet &operator&=(const BddSet &other) {
        bdd_ *= other.bdd_;
        return *this;
    }
    /// Set difference: remove the members of @p other.
    BddSet &operator-=(const BddSet &other) {
        bdd_ *= !other.bdd_;
        return *this;
    }
    bool empty() const { return bdd_.isZero(); }
    const sylvan::Bdd &bdd() const { return bdd_; }

    /// Call @p f(v) for each member v, in increasing order. O(b) per member.
    template <typename F>
    void for_each(F &&f) const {
        detail::for_each_assignment(bdd_, detail::variable_cube(0, bits_, 2), bits_,
                                    [&](const auto &values) { f(detail::decode(values, bits_, 0, 1)); });
    }

  private:
    sylvan::Bdd bdd_;
    std::uint32_t bits_;
};

/**
 * @brief Game arena as binary decision diagrams (Sylvan): a symbolic backend of the Arena concept
 *
 * Vertex ids 0 .. n-1 are encoded in b = ceil(log2 n) bits (at least 1),
 * most significant bit first. A set of vertices is a BDD over the
 * current-state variables 0, 2, ..., 2b-2; the edges are a relation
 * T(x, x') over current and next-state variables, interleaved (bit i of x is
 * variable 2i, of x' variable 2i+1), kept split by the owner of x. Sets only
 * ever hold valid ids (< n).
 *
 * The arena is built from an ExplicitArena, one cube per vertex and per
 * edge; a symbolic input would provide the BDDs directly. All its methods,
 * and those of its sets, must run inside SylvanSession::run(), and the
 * arena must not outlive that call.
 *
 * ### Complexity
 * Construction O((n + m) b) BDD node operations. Set operations, cpre and
 * moves cost polynomially in the sizes of the BDDs involved, not in n.
 */
class SymbolicArena {
  public:
    using Set = BddSet;

    /**
     * @brief A set of moves, a strategy: a relation over current and next-state variables
     *
     * Holds every move it is given, so a vertex may have several; one per
     * vertex is picked for output (arena/solution.hpp).
     */
    class EdgeSet {
      public:
        EdgeSet &operator|=(const EdgeSet &other) {
            bdd_ += other.bdd_;
            return *this;
        }
        /// Keep only the moves from vertices of @p domain.
        void restrict_to(const Set &domain) { bdd_ *= domain.bdd(); }
        bool empty() const { return bdd_.isZero(); }

        /// Call @p f(from, to) for each move, in increasing order of (from, to). O(b) per move.
        template <typename F>
        void for_each(F &&f) const {
            detail::for_each_assignment(bdd_, detail::variable_cube(0, 2 * bits_, 1), 2 * bits_, [&](const auto &values) {
                f(detail::decode(values, bits_, 0, 2), detail::decode(values, bits_, 1, 2));
            });
        }

      private:
        friend class SymbolicArena;
        EdgeSet(sylvan::Bdd bdd, std::uint32_t bits) : bdd_(std::move(bdd)), bits_(bits) {}
        sylvan::Bdd bdd_;
        std::uint32_t bits_;
    };

    /**
     * @brief Encode @p game: its vertices, owners and edges
     *
     * Each vertex's row (its cube and the union of its successors' cubes) is
     * built on its own, and the rows of each owner are joined by a balanced
     * union (detail::BalancedUnion), so that no union involves the whole
     * relation before the last level and O(log n) BDDs are alive at a time.
     * O((n + m) b) BDD node operations for the rows.
     */
    explicit SymbolicArena(const ExplicitArena &game)
        : num_vertices_(game.num_vertices()),
          bits_(std::max<std::uint32_t>(1, std::bit_width(std::max<std::size_t>(num_vertices_, 1) - 1))),
          full_(empty_set()), owned_{empty_set(), empty_set()}, variables_(detail::variable_cube(0, 2 * bits_, 1)) {
        detail::BalancedUnion rows[3]; // by owner: player 0, player 1, other (probabilistic)
        for (Vertex v = 0; v < num_vertices_; ++v) {
            full_.insert(v);
            const int owner = game.owner(v);
            if (owner == 0 || owner == 1) {
                owned_[owner].insert(v);
            }
            auto successors = sylvan::Bdd::bddZero();
            for (const Vertex w : game.successors(v)) {
                successors += detail::vertex_cube(w, bits_, true);
            }
            rows[owner == 0 || owner == 1 ? owner : 2].add(detail::vertex_cube(v, bits_, false) * successors);
        }
        const sylvan::Bdd own[2] = {rows[0].result(), rows[1].result()};
        const auto other = rows[2].result();
        for (const int player : {0, 1}) {
            own_edges_[player] = own[player];
            other_edges_[player] = own[1 - player] + other;
        }
        for (std::uint32_t bit = 0; bit < bits_; ++bit) {
            current_.push_back(detail::bdd_variable(bit, false));
            next_.push_back(detail::bdd_variable(bit, true));
        }
    }

    std::size_t num_vertices() const { return num_vertices_; }
    Set empty_set() const { return {sylvan::Bdd::bddZero(), bits_}; }
    Set full_set() const { return full_; }

    /// The vertices owned by @p player (0 or 1).
    Set owned_by(int player) const {
        assert(player == 0 || player == 1);
        return owned_[player];
    }

    EdgeSet empty_edges() const { return {sylvan::Bdd::bddZero(), bits_}; }

    /// The moves of @p player's vertices in @p from into @p into, all of them: T_player ∧ from ∧ into'.
    EdgeSet moves(int player, const Set &from, const Set &into) const {
        assert(player == 0 || player == 1);
        const auto into_next = into.bdd().Permute(current_, next_);
        return {own_edges_[player] * from.bdd() * into_next, bits_};
    }

    /**
     * @brief Controllable predecessors: the vertices of @p within from which @p player forces the next vertex into @p x
     *
     * As ExplicitArena::cpre(): a @p player vertex of @p within with a
     * successor in @p x, and any other vertex of @p within with a successor
     * in @p x and none in @p within outside @p x. The relation is kept split
     * into the edges T_p of @p player's vertices and T_o of the others, so
     * each relational product (RelPrev: and-exists over the next-state
     * variables, after renaming the set to them) covers only the vertices
     * it decides: within ∧ (∃x'.T_p∧X' ∨ (∃x'.T_o∧X' ∧ ¬∃x'.T_o∧(within∖X)')).
     *
     * @param x Must be a subset of @p within.
     */
    Set cpre(int player, const Set &x, const Set &within) const {
        assert(player == 0 || player == 1);
        const auto mine = x.bdd().RelPrev(own_edges_[player], variables_);
        const auto forced = x.bdd().RelPrev(other_edges_[player], variables_) *
                            !(within.bdd() * !x.bdd()).RelPrev(other_edges_[player], variables_);
        return {within.bdd() * (mine + forced), bits_};
    }

  private:
    std::size_t num_vertices_;
    std::uint32_t bits_;
    Set full_;
    Set owned_[2];
    sylvan::Bdd own_edges_[2];                  // edges from the vertices of player 0, 1
    sylvan::Bdd other_edges_[2];                // edges from the vertices not owned by player 0, 1
    sylvan::BddSet variables_;                  // all current and next-state variables, for RelPrev
    std::vector<std::uint32_t> current_, next_; // variables of each bit, for Permute
};

static_assert(StrategyArena<SymbolicArena>);

} // namespace arena
} // namespace ggg
