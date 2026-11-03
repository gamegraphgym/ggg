cmake_minimum_required(VERSION 3.15)

# Set CMake policy for Boost finding
if(POLICY CMP0167)
    cmake_policy(SET CMP0167 NEW)
endif()

# Find required packages for testing
find_package(Boost REQUIRED COMPONENTS unit_test_framework CONFIG)

# Test executable
add_executable(test_ggg
    libggg/arena/test_arena.cpp
    libggg/arena/test_reachability_example.cpp
    libggg/graphs/test_parity_graph.cpp
    libggg/graphs/test_mean_payoff_graph.cpp
    libggg/graphs/test_priority_utilities.cpp
    libggg/graphs/test_player_utilities.cpp
    libggg/graphs/test_stochastic_discounted_graph.cpp
    libggg/graphs/test_parser.cpp
    libggg/graphs/test_pgsolver_parser.cpp
    libggg/parity/test_aiger_parser.cpp
    libggg/parity/test_hoa_parser.cpp
    main.cpp
)

# Link libraries
target_link_libraries(test_ggg 
    PRIVATE 
        ggg
        Boost::unit_test_framework
)

# Include directories
target_include_directories(test_ggg 
    PRIVATE 
        ${CMAKE_CURRENT_SOURCE_DIR}
        ${CMAKE_SOURCE_DIR}
)

if(GGG_SYMBOLIC)
    target_sources(test_ggg PRIVATE libggg/arena/test_symbolic_arena.cpp libggg/parity/test_aiger_game.cpp
                                    libggg/parity/test_hoa_game.cpp)
    target_link_libraries(test_ggg PRIVATE ggg_symbolic)
endif()

# Add test
add_test(NAME ggg_tests COMMAND test_ggg)

# Solver correctness checks (only for tool families that are built)
if(TOOLS_PARITY OR TOOLS_BUECHI OR TOOLS_MEAN_PAYOFF OR TOOLS_STOCHASTIC_DISCOUNTED)
    add_subdirectory(solver_checks)
endif()
