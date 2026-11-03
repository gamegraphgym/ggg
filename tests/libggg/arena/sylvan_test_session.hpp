#pragma once

#include "libggg/arena/sylvan_session.hpp"

namespace ggg {
namespace test {

/// One Sylvan session for all symbolic tests: Sylvan is a process-wide singleton.
inline const arena::SylvanSession &session() {
    static const arena::SylvanSession instance(1024);
    return instance;
}

} // namespace test
} // namespace ggg
