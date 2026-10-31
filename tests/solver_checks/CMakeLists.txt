# Black-box correctness checks for the solver executables (see check_solvers.py).
# Registered only for the tool families that are being built. Run them with
#   ctest -L solver_check --output-on-failure

find_package(Python3 REQUIRED COMPONENTS Interpreter)

set(GGG_CHECK_SCRIPT ${CMAKE_CURRENT_SOURCE_DIR}/check_solvers.py)
set(GGG_SUITES ${CMAKE_CURRENT_SOURCE_DIR}/../test-suites)

# Games that fail a check because of known, not yet fixed bugs are listed in
# known_failures/<check name>.txt. The check fails on any other failing game and
# on listed games that pass, so a fix must remove its games from the list.
function(ggg_add_solver_check name)
    set(known_failures ${CMAKE_CURRENT_SOURCE_DIR}/known_failures/${name}.txt)
    set(extra_args "")
    if(EXISTS ${known_failures})
        set(extra_args --known-failures ${known_failures})
    endif()
    add_test(NAME solver_check.${name}
             COMMAND ${Python3_EXECUTABLE} ${GGG_CHECK_SCRIPT} ${ARGN} ${extra_args})
    set_tests_properties(solver_check.${name} PROPERTIES LABELS solver_check TIMEOUT 1800)
endfunction()

if(TOOLS_PARITY)
    foreach(solver recursive priority_promotion progressive_small_progress_measures)
        foreach(aspect regions strategies)
            ggg_add_solver_check(parity.${solver}.${aspect}
                parity --suite ${GGG_SUITES}/parity --aspect ${aspect}
                --solver $<TARGET_FILE:ggg_parity_solver_${solver}>)
        endforeach()
    endforeach()
endif()

if(TOOLS_BUECHI)
    foreach(aspect regions strategies)
        ggg_add_solver_check(buechi.attractor.${aspect}
            parity --suite ${GGG_SUITES}/buchi --aspect ${aspect}
            --solver $<TARGET_FILE:ggg_buechi_solver_attractor>)
    endforeach()
endif()

if(TOOLS_MEAN_PAYOFF)
    ggg_add_solver_check(mean_payoff.agree
        agree --suite ${GGG_SUITES}/meanpayoff
        --solver $<TARGET_FILE:ggg_mean_payoff_solver_msca>
        --solver $<TARGET_FILE:ggg_mean_payoff_solver_mse>)
endif()

if(TOOLS_STOCHASTIC_DISCOUNTED)
    ggg_add_solver_check(stochastic_discounted.agree
        agree --suite ${GGG_SUITES}/stochastic_discounted/generated
        --solver $<TARGET_FILE:ggg_stochastic_discounted_solver_value>
        --solver $<TARGET_FILE:ggg_stochastic_discounted_solver_strategy>
        --solver $<TARGET_FILE:ggg_stochastic_discounted_solver_objective>)
endif()
