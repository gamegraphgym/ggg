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
    static constexpr int TABLE_FULL_EXIT_CODE = 4;

    /**
     * @brief Start Lace with one worker thread, like the other solvers, and Sylvan with at most @p memory_mib MiB
     *
     * Sylvan's node table and operation cache are reserved as virtual memory
     * and start at 1/64 of the cap, growing on garbage collection. When the
     * table is full, Sylvan ends the process (exit(1)) from inside run();
     * the session then writes an error naming the cap to standard error and
     * ends the process with TABLE_FULL_EXIT_CODE instead. For more workers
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
