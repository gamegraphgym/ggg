# Black-box correctness checks for the solver executables (see check_solvers.py and check_values.py).
# Registered only for the tool families that are being built. Run them with
#   ctest -L solver_check --output-on-failure

find_package(Python3 REQUIRED COMPONENTS Interpreter)

set(GGG_CHECK_SCRIPT ${CMAKE_CURRENT_SOURCE_DIR}/check_solvers.py)
set(GGG_VALUES_SCRIPT ${CMAKE_CURRENT_SOURCE_DIR}/check_values.py)
set(GGG_SUITES ${CMAKE_CURRENT_SOURCE_DIR}/../test-suites)
set(GGG_REGRESSIONS ${CMAKE_CURRENT_SOURCE_DIR}/../regressions)


# Games that fail a check because of known, not yet fixed bugs are listed in
# known_failures/<check name>.txt. The check fails on any other failing game and
# on listed games that pass, so a fix must remove its games from the list.
function(ggg_add_solver_check name)
    set(known_failures ${CMAKE_CURRENT_SOURCE_DIR}/known_failures/${name}.txt)
    set(extra_args "")
    if(EXISTS ${known_failures})
        set(extra_args --known-failures ${known_failures})
    endif()
    # The first argument is the check's mode; it determines the script.
    list(GET ARGN 0 mode)
    set(script ${GGG_CHECK_SCRIPT})
    if(mode STREQUAL "discounted" OR mode STREQUAL "mean-payoff")
        set(script ${GGG_VALUES_SCRIPT})
    endif()
    add_test(NAME solver_check.${name}
             COMMAND ${Python3_EXECUTABLE} ${script} ${ARGN} ${extra_args})
    # Exit code 77: not applicable (the solver's solution type gives no strategies).
    set_tests_properties(solver_check.${name} PROPERTIES LABELS solver_check TIMEOUT 1800 SKIP_RETURN_CODE 77)
endfunction()

# Random games: a fixed seed makes them reproducible, so the known-failures lists can name them
# (they depend on libstdc++'s random distributions). They are generated into the build directory
# by a fixture that the checks require.
set(GGG_RANDOM_GAMES ${CMAKE_BINARY_DIR}/random_games)

function(ggg_add_random_games name generator)
    add_test(NAME solver_check.games.${name}
             COMMAND ${Python3_EXECUTABLE} ${CMAKE_CURRENT_SOURCE_DIR}/generate_games.py
                     ${GGG_RANDOM_GAMES}/${name} $<TARGET_FILE:${generator}> ${ARGN})
    set_tests_properties(solver_check.games.${name} PROPERTIES LABELS solver_check FIXTURES_SETUP random_games.${name})
endfunction()

# ggg_add_random_check(<games name> <check name> <check script arguments...>)
function(ggg_add_random_check games name)
    ggg_add_solver_check(${name} ${ARGN} --suite ${GGG_RANDOM_GAMES}/${games})
    set_tests_properties(solver_check.${name} PROPERTIES FIXTURES_REQUIRED random_games.${games})
endfunction()

# ggg_add_generator_check(<generator> <invalid parameter sets...>): each set must be rejected
# without a crash, and seeds must reproduce the games (see check_generator.py).
function(ggg_add_generator_check generator)
    add_test(NAME generator_check.${generator}
             COMMAND ${Python3_EXECUTABLE} ${CMAKE_CURRENT_SOURCE_DIR}/check_generator.py
                     $<TARGET_FILE:${generator}> ${CMAKE_BINARY_DIR}/generator_check/${generator} ${ARGN})
endfunction()

# ggg_add_statistics_check(<name> <solver> <game> <statistics...>): the solver reports exactly these statistics, in
# JSON and plain output (see check_statistics.py).
function(ggg_add_statistics_check name solver game)
    add_test(NAME solver_check.statistics.${name}
             COMMAND ${Python3_EXECUTABLE} ${CMAKE_CURRENT_SOURCE_DIR}/check_statistics.py
                     $<TARGET_FILE:${solver}> ${game} ${ARGN})
    set_tests_properties(solver_check.statistics.${name} PROPERTIES LABELS solver_check)
endfunction()

# Every regression game must be where the checks below read it.
add_test(NAME solver_check.regressions_layout
         COMMAND ${Python3_EXECUTABLE} ${CMAKE_CURRENT_SOURCE_DIR}/check_regressions_layout.py
                 ${GGG_REGRESSIONS} parity buechi mean_payoff stochastic_discounted)
set_tests_properties(solver_check.regressions_layout PROPERTIES LABELS solver_check)

# Performance smoke test (issue #61): attractors must stay linear on a 10000-target star game.
function(ggg_add_star_game_check solver)
    add_test(NAME solver_check.star_game.${solver}
             COMMAND ${Python3_EXECUTABLE} ${CMAKE_CURRENT_SOURCE_DIR}/check_star_game.py $<TARGET_FILE:${solver}>)
    set_tests_properties(solver_check.star_game.${solver} PROPERTIES LABELS solver_check TIMEOUT 5)
endfunction()

if(TOOLS_PARITY)
    # The solver command line, shared by all solvers, rejects bad arguments with exit code 2.
    add_test(NAME solver_check.cli
             COMMAND ${Python3_EXECUTABLE} ${CMAKE_CURRENT_SOURCE_DIR}/check_cli.py
                     $<TARGET_FILE:ggg_parity_solver_recursive> ${GGG_SUITES}/parity/test000.dot)
    set_tests_properties(solver_check.cli PROPERTIES LABELS solver_check)
    ggg_add_generator_check(ggg_parity_generate "-vx 0" "-c -3" "--max-priority -1" "-vx 1 -mo 2" "-mo 3 -mxo 2" "-vx 5 -mxo 6")
    ggg_add_random_games(parity ggg_parity_generate --seed 1 -vx 10 -mo 1 -mxo 3 -c 300)
    set(parity_solvers recursive recursive_arena priority_promotion progressive_small_progress_measures)
    set(zielonka_statistics subgames_created max_depth_reached)
    set(parity_game ${GGG_SUITES}/parity/test000.dot)
    ggg_add_statistics_check(parity.recursive ggg_parity_solver_recursive ${parity_game} ${zielonka_statistics})
    ggg_add_statistics_check(parity.recursive_arena ggg_parity_solver_recursive_arena ${parity_game} ${zielonka_statistics})
    ggg_add_statistics_check(parity.priority_promotion ggg_parity_solver_priority_promotion ${parity_game}
        queries promotions dominions max_queries_per_dominion max_promotions_per_dominion)
    ggg_add_statistics_check(parity.progressive_small_progress_measures
        ggg_parity_solver_progressive_small_progress_measures ${parity_game} lifts rounds)
    if(GGG_SYMBOLIC)
        list(APPEND parity_solvers recursive_bdd)
        ggg_add_statistics_check(parity.recursive_bdd ggg_parity_solver_recursive_bdd ${parity_game} ${zielonka_statistics})
        ggg_add_statistics_check(parity.recursive_bdd.aiger ggg_parity_solver_recursive_bdd
            ${GGG_SUITES}/parity/aiger/halfadder_nomatch.aag ${zielonka_statistics})
        ggg_add_statistics_check(parity.recursive_bdd.hoa ggg_parity_solver_recursive_bdd
            ${GGG_SUITES}/parity/hoa/Button.tlsf.ehoa ${zielonka_statistics})
        ggg_add_star_game_check(ggg_parity_solver_recursive_bdd)
        # A full BDD table (--bdd-memory) stops the solver with exit code 4 and a message.
        add_test(NAME solver_check.bdd_memory
                 COMMAND ${Python3_EXECUTABLE} ${CMAKE_CURRENT_SOURCE_DIR}/check_bdd_memory.py
                         $<TARGET_FILE:ggg_parity_solver_recursive_bdd> ${GGG_SUITES}/parity/aiger/large/mult16.aag)
        set_tests_properties(solver_check.bdd_memory PROPERTIES LABELS solver_check)
        # AIGER safety games: realizability against the SYNTCOMP status in each game's comments; and the command line.
        add_test(NAME solver_check.parity.recursive_bdd.aiger
                 COMMAND ${Python3_EXECUTABLE} ${CMAKE_CURRENT_SOURCE_DIR}/check_aiger.py
                         $<TARGET_FILE:ggg_parity_solver_recursive_bdd> ${GGG_SUITES}/parity/aiger)
        add_test(NAME solver_check.cli.aiger
                 COMMAND ${Python3_EXECUTABLE} ${CMAKE_CURRENT_SOURCE_DIR}/check_cli.py
                         $<TARGET_FILE:ggg_parity_solver_recursive_bdd> ${GGG_SUITES}/parity/aiger/halfadder_nomatch.aag)
        set_tests_properties(solver_check.parity.recursive_bdd.aiger solver_check.cli.aiger PROPERTIES LABELS solver_check)
        # Extended-HOA games: realizability against the SYNTCOMP status (status.csv); 200 random games against an
        # explicit expansion solved by the reference Zielonka; and the command line.
        add_test(NAME solver_check.parity.recursive_bdd.hoa
                 COMMAND ${Python3_EXECUTABLE} ${CMAKE_CURRENT_SOURCE_DIR}/check_hoa.py
                         $<TARGET_FILE:ggg_parity_solver_recursive_bdd> --suite ${GGG_SUITES}/parity/hoa)
        add_test(NAME solver_check.random.parity.recursive_bdd.hoa
                 COMMAND ${Python3_EXECUTABLE} ${CMAKE_CURRENT_SOURCE_DIR}/check_hoa.py
                         $<TARGET_FILE:ggg_parity_solver_recursive_bdd> --random 200 --seed 1 --dir ${CMAKE_BINARY_DIR}/random_games/hoa)
        add_test(NAME solver_check.cli.hoa
                 COMMAND ${Python3_EXECUTABLE} ${CMAKE_CURRENT_SOURCE_DIR}/check_cli.py
                         $<TARGET_FILE:ggg_parity_solver_recursive_bdd> ${GGG_SUITES}/parity/hoa/Button.tlsf.ehoa)
        set_tests_properties(solver_check.parity.recursive_bdd.hoa solver_check.random.parity.recursive_bdd.hoa
                             solver_check.cli.hoa PROPERTIES LABELS solver_check)
        # The explicit solvers read AIGER and HOA games too, expanding them in memory: the same checks, directly (the
        # expand.* checks below cover the route through ggg_parity_expand and DOT). The four share ExpandingSolver, so
        # one runs the random games.
        foreach(solver recursive recursive_arena priority_promotion progressive_small_progress_measures)
            add_test(NAME solver_check.parity.${solver}.aiger
                     COMMAND ${Python3_EXECUTABLE} ${CMAKE_CURRENT_SOURCE_DIR}/check_aiger.py
                             $<TARGET_FILE:ggg_parity_solver_${solver}> ${GGG_SUITES}/parity/aiger)
            add_test(NAME solver_check.parity.${solver}.hoa
                     COMMAND ${Python3_EXECUTABLE} ${CMAKE_CURRENT_SOURCE_DIR}/check_hoa.py
                             $<TARGET_FILE:ggg_parity_solver_${solver}> --suite ${GGG_SUITES}/parity/hoa)
            set_tests_properties(solver_check.parity.${solver}.aiger solver_check.parity.${solver}.hoa
                                 PROPERTIES LABELS solver_check TIMEOUT 1800)
        endforeach()
        add_test(NAME solver_check.random.parity.priority_promotion.hoa
                 COMMAND ${Python3_EXECUTABLE} ${CMAKE_CURRENT_SOURCE_DIR}/check_hoa.py
                         $<TARGET_FILE:ggg_parity_solver_priority_promotion>
                         --random 200 --seed 2 --dir ${CMAKE_BINARY_DIR}/random_games/hoa_priority_promotion)
        set_tests_properties(solver_check.random.parity.priority_promotion.hoa PROPERTIES LABELS solver_check TIMEOUT 1800)
        # The same AIGER and HOA checks on the games expanded by ggg_parity_expand and solved explicitly.
        set(expanded_solver ${CMAKE_CURRENT_SOURCE_DIR}/expanded_solver.py)
        add_test(NAME solver_check.parity.expand.aiger
                 COMMAND ${Python3_EXECUTABLE} ${CMAKE_CURRENT_SOURCE_DIR}/check_aiger.py ${expanded_solver} ${GGG_SUITES}/parity/aiger)
        add_test(NAME solver_check.parity.expand.hoa
                 COMMAND ${Python3_EXECUTABLE} ${CMAKE_CURRENT_SOURCE_DIR}/check_hoa.py ${expanded_solver} --suite ${GGG_SUITES}/parity/hoa)
        add_test(NAME solver_check.random.parity.expand.hoa
                 COMMAND ${Python3_EXECUTABLE} ${CMAKE_CURRENT_SOURCE_DIR}/check_hoa.py ${expanded_solver}
                         --random 200 --seed 1 --dir ${CMAKE_BINARY_DIR}/random_games/hoa_expand)
        set_tests_properties(solver_check.parity.expand.aiger solver_check.parity.expand.hoa
                             solver_check.random.parity.expand.hoa PROPERTIES LABELS solver_check
                             ENVIRONMENT "GGG_EXPAND=$<TARGET_FILE:ggg_parity_expand>;GGG_EXPLICIT_SOLVER=$<TARGET_FILE:ggg_parity_solver_recursive>")
    endif()
    foreach(solver ${parity_solvers})
        foreach(aspect regions strategies)
            ggg_add_solver_check(parity.${solver}.${aspect}
                parity --suite ${GGG_SUITES}/parity --suite ${GGG_REGRESSIONS}/parity --aspect ${aspect}
                --solver $<TARGET_FILE:ggg_parity_solver_${solver}>)
            ggg_add_random_check(parity random.parity.${solver}.${aspect}
                parity --aspect ${aspect} --solver $<TARGET_FILE:ggg_parity_solver_${solver}>)
        endforeach()
    endforeach()
    ggg_add_star_game_check(ggg_parity_solver_recursive)
    ggg_add_star_game_check(ggg_parity_solver_recursive_arena)
    ggg_add_star_game_check(ggg_parity_solver_priority_promotion)
endif()

if(TOOLS_BUECHI)
    # Büchi games are parity games with priorities 0 and 1.
    ggg_add_random_games(buechi ggg_parity_generate --seed 2 -vx 10 -mo 1 -mxo 3 -mp 1 -c 300)
    set(buechi_solvers attractor attractor_arena)
    if(GGG_SYMBOLIC)
        list(APPEND buechi_solvers attractor_bdd)
    endif()
    foreach(solver ${buechi_solvers})
        ggg_add_statistics_check(buechi.${solver} ggg_buechi_solver_${solver}
            ${GGG_SUITES}/buechi/buechi_test000.gv rounds)
        foreach(aspect regions strategies)
            ggg_add_solver_check(buechi.${solver}.${aspect}
                parity --suite ${GGG_SUITES}/buechi --suite ${GGG_REGRESSIONS}/buechi --aspect ${aspect}
                --solver $<TARGET_FILE:ggg_buechi_solver_${solver}>)
            ggg_add_random_check(buechi random.buechi.${solver}.${aspect}
                parity --aspect ${aspect} --solver $<TARGET_FILE:ggg_buechi_solver_${solver}>)
        endforeach()
        ggg_add_star_game_check(ggg_buechi_solver_${solver})
    endforeach()
endif()

if(TOOLS_MEAN_PAYOFF)
    ggg_add_generator_check(ggg_mean_payoff_generate "-c -3" "-mw 5 -mxw -5" "-vx 3 -mxo 4" "-mo 0")
    ggg_add_solver_check(mean_payoff.agree
        agree --suite ${GGG_SUITES}/meanpayoff --suite ${GGG_REGRESSIONS}/mean_payoff
        --solver $<TARGET_FILE:ggg_mean_payoff_solver_msca>
        --solver $<TARGET_FILE:ggg_mean_payoff_solver_mse>)
    # Winning regions against brute force over positional strategies.
    ggg_add_random_games(mean_payoff ggg_mean_payoff_generate --seed 3 -vx 6 -mo 1 -mxo 3 -c 300)
    ggg_add_statistics_check(mean_payoff.msca ggg_mean_payoff_solver_msca ${GGG_SUITES}/meanpayoff/test000.dot
        preprocessing_ms solving_ms strategy_player0_ms preprocessing removed_vertices scaling_levels unit_updates
        delta_lifts strategy_player0)
    ggg_add_statistics_check(mean_payoff.mse ggg_mean_payoff_solver_mse ${GGG_SUITES}/meanpayoff/test000.dot
        iterations lifts solving_ms strategy_player0_ms strategy_player0)
    foreach(solver msca mse)
        ggg_add_random_check(mean_payoff random.mean_payoff.${solver}.values
            mean-payoff --solver $<TARGET_FILE:ggg_mean_payoff_solver_${solver}>)
    endforeach()
endif()

if(TOOLS_STOCHASTIC_DISCOUNTED)
    ggg_add_generator_check(ggg_stochastic_discounted_generate "-c -3" "-mw 5 -mxw -5" "-d 1")
    # The probabilities written must pass validation: game 15 had one below 1e-7, written as 0 (libstdc++ draws).
    add_test(NAME generator_check.ggg_stochastic_discounted_generate.probabilities
             COMMAND ${Python3_EXECUTABLE} ${CMAKE_CURRENT_SOURCE_DIR}/check_probabilities.py
                     $<TARGET_FILE:ggg_stochastic_discounted_generate> ${CMAKE_BINARY_DIR}/generator_check/probabilities
                     --seed 1 -c 20 --player-vertices 40)
    set(sd_solvers value strategy objective)
    set(sd_solver_args "")
    foreach(solver ${sd_solvers})
        list(APPEND sd_solver_args --solver $<TARGET_FILE:ggg_stochastic_discounted_solver_${solver}>)
    endforeach()
    ggg_add_random_games(stochastic_discounted ggg_stochastic_discounted_generate --seed 5 -vx 8 -mo 1 -mxo 3 -c 150 --stochastic-successor 0.5)
    ggg_add_solver_check(stochastic_discounted.agree
        agree --suite ${GGG_SUITES}/stochastic_discounted/generated --suite ${GGG_REGRESSIONS}/stochastic_discounted
        ${sd_solver_args})
    ggg_add_random_check(stochastic_discounted random.stochastic_discounted.agree agree ${sd_solver_args})
    set(sd_game ${GGG_SUITES}/stochastic_discounted/generated/test000.dot)
    ggg_add_statistics_check(stochastic_discounted.value ggg_stochastic_discounted_solver_value ${sd_game}
        iterations lifts)
    ggg_add_statistics_check(stochastic_discounted.strategy ggg_stochastic_discounted_solver_strategy ${sd_game}
        iterations switches lp_pivots)
    ggg_add_statistics_check(stochastic_discounted.objective ggg_stochastic_discounted_solver_objective ${sd_game}
        iterations switches stales lp_pivots)
    # Values against the optimal values, and strategies achieving them.
    foreach(solver ${sd_solvers})
        ggg_add_solver_check(stochastic_discounted.${solver}.values
            discounted --suite ${GGG_SUITES}/stochastic_discounted/generated
            --suite ${GGG_REGRESSIONS}/stochastic_discounted
            --solver $<TARGET_FILE:ggg_stochastic_discounted_solver_${solver}>)
        ggg_add_random_check(stochastic_discounted random.stochastic_discounted.${solver}.values
            discounted --solver $<TARGET_FILE:ggg_stochastic_discounted_solver_${solver}>)
    endforeach()
endif()
