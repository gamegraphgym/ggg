#pragma once

#include "libggg/arena/sylvan_session.hpp"
#include <cstddef>

namespace ggg {
namespace test {

/// The memory cap of session(), in MiB.
inline constexpr std::size_t SESSION_MEMORY_MIB = 1024;

/// One Sylvan session for all symbolic tests: Sylvan is a process-wide singleton.
inline const arena::SylvanSession &session() {
    static const arena::SylvanSession instance(SESSION_MEMORY_MIB);
    return instance;
}

} // namespace test
} // namespace ggg
