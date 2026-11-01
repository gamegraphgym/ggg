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
#include <vector>

namespace ggg {
namespace utils {

// C++20 concept to ensure solver has solve method
template <typename SolverType, typename GraphType>
concept HasSolveMethod = requires(SolverType solver, const GraphType &graph) {
    solver.solve(graph);
};

/**
 * @brief Generic wrapper for game solvers
 * @tparam GraphType The graph type (ParityGraph, MeanPayoffGraph)
 * @tparam SolverType The solver class for the graph type
 * @tparam ParserFunc The parser function type
 * @tparam ValidatorFunc The validator function type
 */
template <typename GraphType, typename SolverType, typename ParserFunc, typename ValidatorFunc>
class GameSolverWrapper {
  private:
    struct ParseResult {
        boost::program_options::variables_map vm;
        std::string input; // first positional token; "-" means stdin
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
        desc.add_options()("solver-name", "Output solver name");
        // Do not declare a named --input; we'll treat the first non-option token as input.

#ifdef ENABLE_LOGGING
#if LOG_LEVEL >= 3 // below INFO there is nothing for -v to reveal
        desc.add_options()("verbose,v", boost::program_options::value<std::vector<std::string>>()->multitoken()->zero_tokens(),
                           "Increase verbosity (-v, -vv or -vvv, up to the compiled log level)");
#endif
#endif

        boost::program_options::variables_map vm;

        // Parse manually to handle multiple -v flags and -vv, -vvv style flags.
        // Only interpret -v when logging is enabled; otherwise treat all args as positional.
#ifdef ENABLE_LOGGING
        std::vector<std::string> args;
        int verbosity = 0;

        for (int i = 1; i < argc; ++i) {
            std::string arg = argv[i];
            if (arg == "-v" || arg == "--verbose") {
                verbosity++;
            } else if (arg.size() > 2 && arg.rfind("-v", 0) == 0) {
                // Count multiple v's in -vvv style
                verbosity = static_cast<int>(arg.size()) - 1;
            } else {
                args.push_back(arg);
            }
        }
#else
        // Logging disabled: preserve all args
        std::vector<std::string> args;
        int verbosity = 0;
        for (int i = 1; i < argc; ++i)
            args.push_back(argv[i]);
#endif

        // Create modified argv (args contains either filtered args or all args)
        std::vector<char *> new_argv;
        new_argv.push_back(argv[0]);
        for (const auto &arg : args) {
            new_argv.push_back(const_cast<char *>(arg.c_str()));
        }

        // Parse known options; allow unrecognized to collect the first positional token as input
        auto parsed = boost::program_options::command_line_parser(static_cast<int>(new_argv.size()), new_argv.data())
                          .options(desc)
                          .allow_unregistered()
                          .run();

        boost::program_options::store(parsed, vm);
        boost::program_options::notify(vm);

        // Collect positional tokens (unrecognized by Boost) and choose the first as input
        auto unrecognized = boost::program_options::collect_unrecognized(parsed.options, boost::program_options::include_positional);

        // If help requested, print a synopsis that includes the positional input parameter
        if (vm.count("help")) {
            std::cout << "Usage: " << argv[0] << " [options] <input>\n\n";
            std::cout << desc << std::endl;
            exit(0);
        }

        // Determine input file: first positional token (required). Do not accept a missing positional.
        if (unrecognized.empty()) {
            std::cerr << "Error: missing required positional argument <input>\n";
            std::cerr << "Usage: " << argv[0] << " [options] <input>\n\n";
            std::cerr << desc << std::endl;
            exit(2);
        }

        std::string input_file = unrecognized.front();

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
        try {
            auto parsed = parse_command_line(argc, argv);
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
            std::shared_ptr<GraphType> graph;

            LGG_INFO("Parsing input from: ", (input_file == "-" ? "stdin" : input_file));

            // Parsing, preparation (validation and priority compression) and solving are timed separately,
            // in ms truncated to microseconds.
            const auto elapsed_ms = [](auto since) {
                const auto us = std::chrono::duration_cast<std::chrono::microseconds>(std::chrono::steady_clock::now() - since);
                return us.count() / 1000.0;
            };
            const auto parse_start = std::chrono::steady_clock::now();
            if (input_file == "-") {
                graph = parser_func(std::cin);
            } else {
                graph = parser_func(input_file);
            }

            const double parse_time = elapsed_ms(parse_start);
            LGG_INFO("Successfully parsed game with ", boost::num_vertices(*graph), " vertices");

            // Validate, then normalise: solvers assume compressed priorities (largest priority <= |V|)
            const auto prep_start = std::chrono::steady_clock::now();
            LGG_DEBUG("Validating graph");
            validator_func(*graph);
            LGG_DEBUG("Graph validation passed");
            if constexpr (graphs::HasPriorityOnVertices<GraphType>) {
                graphs::priority_utilities::compress_priorities(*graph);
            }
            const double prep_time = elapsed_ms(prep_start);

            // Create solver and measure time
            SolverType solver;
            LGG_DEBUG("Starting solver: ", solver.get_name());

            static_assert(HasSolveMethod<SolverType, GraphType>,
                          "Solver must have solve() method");

            const auto solve_start = std::chrono::steady_clock::now();
            auto solution = solver.solve(*graph);
            const double solve_time = elapsed_ms(solve_start);
            const double total_time = elapsed_ms(parse_start);

            LGG_DEBUG("Solver completed in ", solve_time, " milliseconds");

            LGG_INFO("Solver completed; emitting results");

            // Output results
            if (vm.count("time-only")) {
                std::cout << "Time to solve: " << solve_time << " ms" << std::endl;
                std::cout << "Time to parse: " << parse_time << " ms" << std::endl;
                std::cout << "Time to prepare: " << prep_time << " ms" << std::endl;
                std::cout << "Total time: " << total_time << " ms" << std::endl;
            } else {
                if (output_format == "json") {
                    // One struct with time and solution JSON
                    std::cout << "{\"time\": " << total_time << ", \"parse_time\": " << parse_time << ", \"prep_time\": " << prep_time
                              << ", \"solve_time\": " << solve_time << ", \"solution\": " << solutions::to_json(*graph, solution) << "}" << std::endl;
                } else {
                    // plain: human-readable, vertices identified by name
                    std::cout << "Game parsed in " << parse_time << " ms, prepared in " << prep_time << " ms, solved in " << solve_time << " ms." << std::endl;
                    solutions::write_plain(std::cout, *graph, solution);
                    std::cout << std::endl;
                }
            }

            return 0;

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
        auto validator_func = [](const GraphType &graph) { ValidatorType::validate(graph); };                              \
        return ggg::utils::GameSolverWrapper<GraphType, SolverType, decltype(parser_func), decltype(validator_func)>::run( \
            argc, argv, parser_func, validator_func);                                                                      \
    }

} // namespace utils
} // namespace ggg
