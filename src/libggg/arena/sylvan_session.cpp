#include "libggg/arena/sylvan_session.hpp"
#include <cstddef>
#include <exception>
#include <stdexcept>
#include <sylvan.h>

using namespace sylvan; // sylvan.h declares its C API in namespace sylvan under C++, but its macros are unqualified

namespace {

bool active = false;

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

SylvanSession::SylvanSession(std::size_t memory) {
    if (active) {
        throw std::logic_error("SylvanSession: only one session per process");
    }
    active = true;
    lace_start(1, 0);
    sylvan_set_limits(memory << 20, 1, 6);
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
    RUN(run_work, &work, &error);
    if (error) {
        std::rethrow_exception(error);
    }
}

} // namespace arena
} // namespace ggg
