#pragma once

#include "libggg/arena/vertex_set.hpp"
#include <utility>
#include <vector>

namespace ggg {
namespace arena {

/**
 * @brief Set of moves (edges) of the explicit arena, a strategy: the explicit EdgeSet
 *
 * A list of (vertex, successor) pairs. Solvers build strategies from it with
 * disjoint domains, and ExplicitArena::moves adds one move per vertex, so in
 * practice each vertex has at most one move and positional extraction is a
 * lookup (arena/solution.hpp).
 *
 * ### Complexity
 * add O(1) amortised; `|=` O(size of the other list); restrict_to O(size); space 8 bytes per move.
 */
class MoveList {
  public:
    void add(Vertex from, Vertex to) { moves_.push_back({from, to}); }

    MoveList &operator|=(const MoveList &other) {
        moves_.insert(moves_.end(), other.moves_.begin(), other.moves_.end());
        return *this;
    }

    /// Keep only the moves from vertices of @p domain.
    void restrict_to(const VertexSet &domain) {
        std::erase_if(moves_, [&](const auto &move) { return !domain.contains(move.first); });
    }

    bool empty() const { return moves_.empty(); }

    /// Call @p f(from, to) for each move.
    template <typename F>
    void for_each(F &&f) const {
        for (const auto &[from, to] : moves_) {
            f(from, to);
        }
    }

  private:
    std::vector<std::pair<Vertex, Vertex>> moves_;
};

} // namespace arena
} // namespace ggg
