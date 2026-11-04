#pragma once

#include <cstddef>
#include <functional>

namespace ggg {
namespace arena {

/**
 * @brief Owns the Sylvan BDD package and its Lace worker threads for its lifetime
 *
 * Sylvan keeps global state, so at most one session exists per process at a
 * time. Every Sylvan call, including creating, copying and destroying a
 * sylvan::Bdd, must run on a Lace worker: inside run(). Objects that hold
 * BDDs (SymbolicArena and its sets) must not outlive the run() call that made
 * them. Built only with the CMake option GGG_SYMBOLIC (library ggg_symbolic).
 */
class SylvanSession {
  public:
    /// Exit code of the process when Sylvan's node table or operation cache is full inside run().
    static constexpr int TableFullExitCode = 4;

    /// Maximum sizes of Sylvan's node table and operation cache.
    struct Sizes {
        int table_ratio;   ///< log2 of table nodes per cache entry, as sylvan_set_limits() takes it
        std::size_t table; ///< nodes
        std::size_t cache; ///< entries
    };

    /**
     * @brief The sizes a session with a cap of @p memory_mib MiB gives Sylvan
     *
     * Sylvan sizes its node table (24 bytes a node) and operation cache (36
     * bytes an entry) in powers of two, doubling both while twice their total
     * stays below the cap, so a fixed table:cache ratio uses between half and
     * all of the cap (2:1 at 5120 MiB: 2.6 GiB). This takes 4:1 where it gives
     * a larger table than 2:1: twice the nodes and the same cache (5120 MiB:
     * 4.1 GiB). Not 8:1: it adds nodes only by halving the cache, which slows
     * down games that fit (30% on an AIGER game at 1024 MiB). O(log of the cap).
     */
    static Sizes sizes(std::size_t memory_mib);

    /**
     * @brief Start Lace with one worker thread, like the other solvers, and Sylvan with at most @p memory_mib MiB
     *
     * Sylvan's node table and operation cache, of sizes(@p memory_mib), are reserved as virtual memory
     * and start at 1/64 of those sizes, growing on garbage collection. When the
     * table is full, Sylvan ends the process (exit(1)) from inside run();
     * the session then writes an error naming the cap to standard error and
     * ends the process with TableFullExitCode instead. For more workers
     * (parallel BDD operations), change the lace_start() call in
     * sylvan_session.cpp (0 means one per hardware thread).
     */
    explicit SylvanSession(std::size_t memory_mib);
    ~SylvanSession();
    SylvanSession(const SylvanSession &) = delete;
    SylvanSession &operator=(const SylvanSession &) = delete;

    /// Run @p work on a Lace worker and wait for it; an exception it throws is rethrown here.
    void run(const std::function<void()> &work) const;
};

} // namespace arena
} // namespace ggg
