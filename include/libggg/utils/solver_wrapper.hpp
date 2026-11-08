#pragma once

#include "libggg/graphs/graph_utilities.hpp"
#include "libggg/graphs/priority_utilities.hpp"
#include "libggg/graphs/validator.hpp"
#include "libggg/solutions/concepts.hpp"
#include "libggg/solutions/serialize.hpp"
#include "libggg/solvers/solver.hpp"
#include "libggg/utils/logging.hpp"
#include <boost/graph/adjacency_list.hpp>
#include <boost/program_options.hpp>
#include <chrono>
#include <concepts>
#include <iostream>
#include <memory>
#include <string>
#include <type_traits>
#include <variant>
#include <vector>

namespace ggg {
namespace utils {

// C++20 concept to ensure solver has solve method
template <typename SolverType, typename GraphType>
concept HasSolveMethod = requires(SolverType solver, const GraphType &graph) {
    solver.solve(graph);
};

/// Solvers with command-line options of their own (e.g. arena::SylvanOptions): added to the options, set before solving.
template <typename SolverType>
concept HasSolverOptions = requires(SolverType solver, boost::program_options::options_description &options,
                                    const boost::program_options::variables_map &values) {
    SolverType::add_options(options);
    solver.set_options(values);
};

/// A std::variant: an input of one of several kinds, such as parity::Input.
template <typename T>
constexpr bool IS_VARIANT = false;
template <typename... Ts>
constexpr bool IS_VARIANT<std::variant<Ts...>> = true;

/**
 * @brief Generic wrapper for game solvers
 * @tparam GraphType The game type: a graph (parity::graph::Graph, ...), another input (parity::aiger::Circuit), or a
 *         std::variant of these, for which the validator and the solver take each alternative
 * @tparam SolverType The solver class for the graph type
 * @tparam ParserFunc The parser function type
 * @tparam ValidatorFunc The validator function type
 */
template <typename GraphType, typename SolverType, typename ParserFunc, typename ValidatorFunc>
class GameSolverWrapper {
  private:
    // A Boost graph, as opposed to another input such as parity::aiger::Circuit (the graph concepts need graph_traits).
    template <typename Game>
    static constexpr bool IsGraph = requires { typename Game::vertex_descriptor; };

    struct ParseResult {
        boost::program_options::variables_map vm;
        std::string input; // "-" means stdin
    };
    /**
     * @brief Parse command line options
     */
    static ParseResult parse_command_line(int argc, char *argv[]) {
        boost::program_options::options_description desc("Solver Options");
        desc.add_options()("help,h", "Show help message");
        // Output format flag: plain (default) or json
        desc.add_options()("format,f", boost::program_options::value<std::string>()->default_value("plain"), "Output format: plain | json (default: plain)");
        desc.add_options()("time-only,t", "Only output the times to solve, parse and prepare (validate and compress priorities), and the total (in milliseconds)");
        desc.add_options()("statistics-only,s", "Output the times (as --time-only) and the solver's statistics, without the solution (with -f json as one JSON object)");
        desc.add_options()("solver-name", "Output solver name");
        desc.add_options()("no-validate", "Skip the validation of the input: only for inputs known to be valid, such as generated benchmarks");
        if constexpr (HasSolverOptions<SolverType>) {
            SolverType::add_options(desc);
        }

#ifdef ENABLE_LOGGING
#if LOG_LEVEL >= 3 // below INFO there is nothing for -v to reveal
        // Listed for --help; -v, -vv, ... are counted below, before Boost sees them.
        desc.add_options()("verbose,v", "Increase verbosity (-v, -vv or -vvv, up to the compiled log level)");
#endif
#endif

        boost::program_options::options_description hidden;
        hidden.add_options()("input", boost::program_options::value<std::string>());
        boost::program_options::options_description all;
        all.add(desc).add(hidden);
        boost::program_options::positional_options_description positional;
        positional.add("input", 1);

        // Count -v, -vv, -vvv and --verbose (repeatable) and pass all other arguments on to Boost.
        // Only interpret -v when logging is enabled; otherwise Boost rejects it.
        std::vector<char *> args{argv[0]};
        int verbosity = 0;
        for (int i = 1; i < argc; ++i) {
            const std::string arg = argv[i];
#ifdef ENABLE_LOGGING
            if (arg == "--verbose") {
                verbosity++;
                continue;
            }
            if (arg.size() >= 2 && arg[0] == '-' && arg.find_first_not_of('v', 1) == std::string::npos) {
                verbosity += static_cast<int>(arg.size()) - 1;
                continue;
            }
#endif
            args.push_back(argv[i]);
        }

        boost::program_options::variables_map vm;
        boost::program_options::store(boost::program_options::command_line_parser(static_cast<int>(args.size()), args.data())
                                          .options(all)
                                          .positional(positional)
                                          .run(),
                                      vm);
        boost::program_options::notify(vm);

        if (vm.count("help")) {
            std::cout << "Usage: " << argv[0] << " [options] <input>\n\n";
            std::cout << desc << std::endl;
            exit(0);
        }

        const auto &format = vm["format"].template as<std::string>();
        if (format != "plain" && format != "json") {
            throw boost::program_options::error("--format must be plain or json, not '" + format + "'");
        }

        if (!vm.count("input")) {
            throw boost::program_options::error("missing required positional argument <input>");
        }
        std::string input_file = vm["input"].template as<std::string>();

#ifdef ENABLE_LOGGING
        if (verbosity > 0) {
            auto log_level = verbosity_to_log_level(verbosity);
            ggg::utils::set_log_level(log_level);
            LGG_INFO("Logging level set to ", static_cast<int>(log_level));
        }
#endif

        return ParseResult{std::move(vm), std::move(input_file)};
    }

  public:
    static int run(int argc, char *argv[], ParserFunc parser_func, ValidatorFunc validator_func) {
        ParseResult parsed;
        try {
            parsed = parse_command_line(argc, argv);
        } catch (const boost::program_options::error &e) {
            std::cerr << "Error: " << e.what() << "\nUsage: " << argv[0] << " [options] <input> (see --help)" << std::endl;
            return 2;
        }
        try {
            auto &vm = parsed.vm;

            LGG_DEBUG("Starting GameSolverWrapper");

            if (vm.count("solver-name")) {
                SolverType solver;
                std::cout << solver.get_name() << std::endl;
                return 0;
            }

            // Parse input game
            std::string input_file = parsed.input;
            std::string output_format = vm["format"].template as<std::string>();
            std::shared_ptr<GraphType> input;

            LGG_INFO("Parsing input from: ", (input_file == "-" ? "stdin" : input_file));

            // Parsing, preparation (validation and priority compression) and solving are timed separately,
            // in ms truncated to microseconds.
            const auto elapsed_ms = [](auto since) {
                const auto us = std::chrono::duration_cast<std::chrono::microseconds>(std::chrono::steady_clock::now() - since);
                return us.count() / 1000.0;
            };
            const auto parse_start = std::chrono::steady_clock::now();
            if (input_file == "-") {
                input = parser_func(std::cin);
            } else {
                input = parser_func(input_file);
            }

            const double parse_time = elapsed_ms(parse_start);
            // An input of several kinds (std::variant) is validated, prepared, solved and written as the kind it holds.
            const auto solve_and_write = [&](auto &game) {
                using Game = std::remove_cvref_t<decltype(game)>;
                if constexpr (IsGraph<Game>) {
                    LGG_INFO("Successfully parsed game with ", boost::num_vertices(game), " vertices");
                }

                // Validate, then normalise: solvers assume compressed priorities (largest priority <= |V|)
                const auto prep_start = std::chrono::steady_clock::now();
                if (!vm.count("no-validate")) {
                    LGG_DEBUG("Validating graph");
                    validator_func(game);
                    LGG_DEBUG("Graph validation passed");
                }
                if constexpr (IsGraph<Game>) { // nested: HasPriorityOnVertices<non-graph> is a hard error, even after &&
                    if constexpr (graphs::HasPriorityOnVertices<Game>) {
                        graphs::priority_utilities::compress_priorities(game);
                    }
                }
                const double prep_time = elapsed_ms(prep_start);

                // Create solver and measure time
                SolverType solver;
                if constexpr (HasSolverOptions<SolverType>) {
                    solver.set_options(vm);
                }
                LGG_DEBUG("Starting solver: ", solver.get_name());

                static_assert(HasSolveMethod<SolverType, Game>,
                              "Solver must have solve() method");

                const auto solve_start = std::chrono::steady_clock::now();
                auto solution = solver.solve(game);
                const double solve_time = elapsed_ms(solve_start);
                const double total_time = elapsed_ms(parse_start);

                LGG_DEBUG("Solver completed in ", solve_time, " milliseconds");

                LGG_INFO("Solver completed; emitting results");

                // Output results
                const bool statistics_only = vm.count("statistics-only") > 0;
                if (output_format == "json" && (statistics_only || !vm.count("time-only"))) {
                    // One struct with times, the solver's statistics if it has them, and the solution unless statistics only
                    std::cout << "{\"time_parse\": " << parse_time << ", \"time_prep\": " << prep_time << ", \"time_solve\": " << solve_time
                              << ", \"time_total\": " << total_time;
                    if constexpr (solutions::HasStatistics<decltype(solution)>) {
                        std::cout << ", \"statistics\": ";
                        solutions::write_statistics(std::cout, solution, true);
                    }
                    if (!statistics_only) {
                        std::cout << ", \"solution\": " << solutions::to_json(game, solution);
                    }
                    std::cout << "}" << std::endl;
                } else if (statistics_only || vm.count("time-only")) {
                    std::cout << "Time to solve: " << solve_time << " ms" << std::endl;
                    std::cout << "Time to parse: " << parse_time << " ms" << std::endl;
                    std::cout << "Time to prepare: " << prep_time << " ms" << std::endl;
                    std::cout << "Total time: " << total_time << " ms" << std::endl;
                    if constexpr (solutions::HasStatistics<decltype(solution)>) {
                        if (statistics_only) {
                            solutions::write_statistics(std::cout, solution, false);
                        }
                    }
                } else {
                    // plain: human-readable, vertices identified by name
                    std::cout << "Game parsed in " << parse_time << " ms, prepared in " << prep_time << " ms, solved in " << solve_time << " ms." << std::endl;
                    solutions::write_plain(std::cout, game, solution);
                    std::cout << std::endl;
                    if constexpr (solutions::HasStatistics<decltype(solution)>) {
                        solutions::write_statistics(std::cout, solution, false);
                    }
                }

                return 0;
            };
            if constexpr (IS_VARIANT<GraphType>) {
                return std::visit(solve_and_write, *input);
            } else {
                return solve_and_write(*input);
            }

        } catch (const ggg::graphs::ParseError &e) {
            LGG_ERROR("ParseError caught: ", e.what());
            std::cerr << "Parse error: " << e.what() << std::endl;
            return 2;
        } catch (const ggg::graphs::GraphValidationError &e) {
            // Catch validation errors that might occur during parsing or other stages
            LGG_ERROR("Validation error: ", e.what());
            std::cerr << "Validation Error: " << e.what() << std::endl;
            return 3;
        } catch (const std::exception &e) {
            LGG_ERROR("Exception caught: ", e.what());
            std::cerr << "Error: " << e.what() << std::endl;
            return 1;
        }
    }
};

/**
 * @brief Macro to create main functions for game solvers with validation
 * @param GraphType The game graph type (e.g., graphs::ParityGraph)
 * @param ParserFunc The parser function name (e.g., ggg::parity::graph::parse_dot)
 * @param ValidatorType The validator type (e.g., StandardValidator or NoOpValidator)
 * @param SolverType The solver class
 */
#define GGG_GAME_SOLVER_MAIN(GraphType, ParserFunc, ValidatorType, SolverType)                                             \
    int main(int argc, char *argv[]) {                                                                                     \
        auto parser_func = [](auto &&input) { return ParserFunc(input); };                                                 \
        auto validator_func = [](const auto &game) { ValidatorType::validate(game); };                                     \
        return ggg::utils::GameSolverWrapper<GraphType, SolverType, decltype(parser_func), decltype(validator_func)>::run( \
            argc, argv, parser_func, validator_func);                                                                      \
    }

} // namespace utils
} // namespace ggg
