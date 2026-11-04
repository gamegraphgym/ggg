#include "libggg/arena/sylvan_session.hpp"
#include <atomic>
#include <cstddef>
#include <cstdio>
#include <cstdlib>
#include <exception>
#include <stdexcept>
#include <sylvan.h>

using namespace sylvan; // sylvan.h declares its C API in namespace sylvan under C++, but its macros are unqualified

namespace {

bool active = false;
std::size_t memory_mib = 0;
std::atomic<bool> working{false}; // inside run()

// Sylvan has no error hook: when its node table or cache is full it prints a line and calls exit(1) (Sylvan 1.11,
// the pinned version; recheck on upgrade). An exit during run() can only come from Sylvan, so replace it by a clear
// message and a distinct exit code.
void on_exit() {
    if (working) {
        std::fprintf(stderr,
                     "Error: out of BDD memory (Sylvan's table is full at %zu MiB); retry with a larger --bdd-memory\n",
                     memory_mib);
        std::fflush(stderr);
        std::_Exit(ggg::arena::SylvanSession::TableFullExitCode);
    }
}

// The sizes sylvan_set_limits() of Sylvan 1.11 takes for a table:cache ratio of 2^ratio: 24 bytes a node, 36 a cache
// entry, both doubled while twice their total stays below the cap (recheck on upgrade; a test compares with Sylvan).
ggg::arena::SylvanSession::Sizes limits(std::size_t cap, int ratio) {
    std::size_t table = std::size_t{1} << ratio;
    std::size_t cache = 1;
    while (2 * (table * 24 + cache * 36) < cap && table < (std::size_t{1} << 42)) {
        table *= 2;
        cache *= 2;
    }
    return {ratio, table, cache};
}

// The only Lace task: calls the function behind the pointer. Exceptions must not cross Lace's C frames.
VOID_TASK_2(run_work, const std::function<void()> *, work, std::exception_ptr *, error) {
    try {
        (*work)();
    } catch (...) {
        *error = std::current_exception();
    }
}

} // namespace

namespace ggg {
namespace arena {

SylvanSession::Sizes SylvanSession::sizes(std::size_t memory_mib) {
    const auto narrow = limits(memory_mib << 20, 1);
    const auto wide = limits(memory_mib << 20, 2);
    return wide.table > narrow.table ? wide : narrow; // then twice the nodes, the same cache
}

SylvanSession::SylvanSession(std::size_t memory) {
    if (active) {
        throw std::logic_error("SylvanSession: only one session per process");
    }
    [[maybe_unused]] static const int registered = std::atexit(on_exit);
    active = true;
    memory_mib = memory;
    lace_start(1, 0);
    sylvan_set_limits(memory << 20, sizes(memory).table_ratio, 6);
    sylvan_init_package();
    sylvan_init_bdd();
}

SylvanSession::~SylvanSession() {
    sylvan_quit();
    lace_stop();
    active = false;
}

void SylvanSession::run(const std::function<void()> &work) const {
    std::exception_ptr error;
    working = true;
    RUN(run_work, &work, &error);
    working = false;
    if (error) {
        std::rethrow_exception(error);
    }
}

} // namespace arena
} // namespace ggg
