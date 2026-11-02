#pragma once

#include "libggg/arena/sylvan_session.hpp"
#include <boost/program_options.hpp>
#include <cstddef>
#include <string>

namespace ggg {
namespace arena {

/**
 * @brief The command-line option of the solvers on Sylvan BDDs: --bdd-memory, the memory cap of their SylvanSession
 *
 * A base class of those solvers; the solver command line (utils::GameSolverWrapper)
 * adds the option and sets it on the solver before it solves.
 */
class SylvanOptions {
  public:
    static void add_options(boost::program_options::options_description &options) {
        namespace po = boost::program_options;
        options.add_options()(
            "bdd-memory",
            po::value<std::size_t>()->default_value(DEFAULT_MIB)->notifier([](std::size_t mib) {
                if (mib < 16 || mib > (std::size_t{1} << 20)) {
                    throw po::error("--bdd-memory must be between 16 and 1048576 MiB, not " + std::to_string(mib));
                }
            }),
            ("Memory for BDDs in MiB; when it is full, the solver stops with exit code " +
             std::to_string(SylvanSession::TABLE_FULL_EXIT_CODE))
                .c_str());
    }
    void set_options(const boost::program_options::variables_map &options) {
        memory_mib_ = options["bdd-memory"].as<std::size_t>();
    }

  protected:
    /// The memory cap for the solver's SylvanSession, in MiB.
    std::size_t bdd_memory_mib() const { return memory_mib_; }

  private:
    static constexpr std::size_t DEFAULT_MIB = 1024;
    std::size_t memory_mib_ = DEFAULT_MIB;
};

} // namespace arena
} // namespace ggg
