#pragma once

#include <bit>
#include <cassert>
#include <cstddef>
#include <cstdint>
#include <limits>
#include <vector>

namespace ggg {
namespace arena {

/// Vertex id in an arena: 0 .. n-1.
using Vertex = std::uint32_t;

/// Marks "no vertex", e.g. a vertex without a strategy move.
inline constexpr Vertex NO_VERTEX = std::numeric_limits<Vertex>::max();

/**
 * @brief Set of vertices of a fixed universe 0 .. n-1, stored as a bitset
 *
 * The explicit arena's set type: subgames, regions and targets are masks over
 * the arena's vertex ids, so nothing is copied when a solver restricts to a subgame.
 *
 * ### Complexity
 * insert and contains take O(1); bulk operations (`|=`, `&=`, `-=`, empty,
 * for_each) take O(n/64) words, plus O(1) per member for for_each.
 * Space n/8 bytes.
 */
class VertexSet {
  public:
    VertexSet() = default;

    /// The empty set (or, with @p full, the whole universe) over @p n vertices.
    explicit VertexSet(std::size_t n, bool full = false)
        : size_(n), words_((n + 63) / 64, full ? ~std::uint64_t{0} : 0) {
        if (full && n % 64 != 0) {
            words_.back() = (std::uint64_t{1} << (n % 64)) - 1; // keep bits beyond n clear
        }
    }

    void insert(Vertex v) {
        assert(v < size_);
        words_[v / 64] |= std::uint64_t{1} << (v % 64);
    }
    bool contains(Vertex v) const {
        assert(v < size_);
        return (words_[v / 64] >> (v % 64)) & 1U;
    }

    VertexSet &operator|=(const VertexSet &other) {
        assert(size_ == other.size_);
        for (std::size_t i = 0; i < words_.size(); ++i) {
            words_[i] |= other.words_[i];
        }
        return *this;
    }
    VertexSet &operator&=(const VertexSet &other) {
        assert(size_ == other.size_);
        for (std::size_t i = 0; i < words_.size(); ++i) {
            words_[i] &= other.words_[i];
        }
        return *this;
    }
    /// Set difference: remove the members of @p other.
    VertexSet &operator-=(const VertexSet &other) {
        assert(size_ == other.size_);
        for (std::size_t i = 0; i < words_.size(); ++i) {
            words_[i] &= ~other.words_[i];
        }
        return *this;
    }

    bool empty() const {
        for (const auto word : words_) {
            if (word != 0) {
                return false;
            }
        }
        return true;
    }

    /// Call @p f(v) for each member v, in increasing order.
    template <typename F>
    void for_each(F &&f) const {
        for (std::size_t i = 0; i < words_.size(); ++i) {
            for (auto word = words_[i]; word != 0; word &= word - 1) {
                f(static_cast<Vertex>(i * 64 + std::countr_zero(word)));
            }
        }
    }

  private:
    std::size_t size_ = 0;
    std::vector<std::uint64_t> words_;
};

} // namespace arena
} // namespace ggg
