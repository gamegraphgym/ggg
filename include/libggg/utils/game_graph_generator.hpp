#pragma once

#include <boost/program_options.hpp>
#include <filesystem>
#include <fstream>
#include <iostream>
#include <numeric>
#include <random>
#include <string>
#include <unordered_set>
#include <utility>
#include <vector>

namespace ggg {
namespace utils {

namespace po = boost::program_options;

/**
 * @brief @p k distinct integers drawn uniformly from [0, @p n), as the successors of a generated vertex.
 *
 * Every k-subset is equally likely. Floyd's algorithm, O(k) expected time, when k is small against n; otherwise a
 * partial Fisher-Yates shuffle of [0, n), O(n), which a k of that size costs anyway. Requires 0 <= k <= n.
 */
inline std::vector<int> sample_distinct(int n, int k, std::mt19937 &gen) {
    std::vector<int> chosen;
    chosen.reserve(k);
    if (4LL * k >= n) {
        std::vector<int> all(n);
        std::iota(all.begin(), all.end(), 0);
        for (int i = 0; i < k; ++i) {
            std::swap(all[i], all[std::uniform_int_distribution<int>(i, n - 1)(gen)]);
            chosen.push_back(all[i]);
        }
        return chosen;
    }
    std::unordered_set<int> seen;
    for (int j = n - k; j < n; ++j) {
        const int t = std::uniform_int_distribution<int>(0, j)(gen);
        const int pick = seen.count(t) ? j : t; // Floyd: t if unused, else j, which no earlier step can have picked
        seen.insert(pick);
        chosen.push_back(pick);
    }
    return chosen;
}

class GameGraphGenerator {
  public:
    explicit GameGraphGenerator(const std::string &desc_name) : desc_(desc_name) {
        // common options used by all generators
        desc_.add_options()("help,h", "Show help message");
        desc_.add_options()("output-dir,o", po::value<std::string>()->default_value("./generated"), "Output directory");
        desc_.add_options()("seed", po::value<unsigned int>(), "Random seed (default: random)");
        desc_.add_options()("verbose", po::bool_switch()->default_value(false), "Verbose output");
        desc_.add_options()("count,c", po::value<int>()->default_value(1), "Number of games to generate");
    }

    int run(int argc, char *argv[]) {
        po::variables_map vm;
        try {
            // Multi-letter aliases such as -mo are additional long option names, given with one dash.
            po::store(po::command_line_parser(argc, argv)
                          .options(desc_)
                          .style(po::command_line_style::default_style |
                                 po::command_line_style::allow_long_disguise)
                          .run(),
                      vm);
            po::notify(vm);
        } catch (const std::exception &e) {
            std::cerr << "Error parsing options: " << e.what() << std::endl;
            return 1;
        }

        if (vm.count("help")) {
            std::cout << desc_ << std::endl;
            return 0;
        }

        const auto output_dir = vm["output-dir"].as<std::string>();
        const auto count = vm["count"].as<int>();
        unsigned int seed = vm.count("seed") ? vm["seed"].as<unsigned int>() : std::random_device{}();
        const bool verbose = vm["verbose"].as<bool>();

        if (count < 0) {
            std::cerr << "Error: count must be >= 0" << std::endl;
            return 1;
        }
        if (!validate_parameters(vm))
            return 1;

        std::filesystem::create_directories(output_dir);

        std::mt19937 gen(seed);

        print_generation_info(vm, output_dir, count);
        std::cout << "Seed: " << seed << std::endl;

        for (int i = 0; i < count; ++i) {
            const auto filename = std::filesystem::path(output_dir) / (get_filename_prefix() + std::to_string(i) + ".dot");
            std::ofstream ofs(filename);
            if (!ofs) {
                std::cerr << "Failed to open output file: " << filename << std::endl;
                return 1;
            }

            generate_single_game(vm, gen, ofs);

            if (verbose)
                std::cout << "Wrote: " << filename << std::endl;
        }

        return 0;
    }

  protected:
    po::options_description desc_;

    virtual bool validate_parameters(const po::variables_map &vm) = 0;
    virtual void print_generation_info(const po::variables_map &vm, const std::string &output_dir, int count) = 0;
    virtual std::string get_filename_prefix() const = 0;
    virtual void generate_single_game(const po::variables_map &vm, std::mt19937 &gen, std::ofstream &file) = 0;
};

} // namespace utils
} // namespace ggg