#include "libggg/arena/attractor.hpp"
#include "libggg/arena/reachability_example.hpp"
#include "libggg/arena/round_arena.hpp"
#include "libggg/arena/round_game.hpp"
#include "libggg/arena/solution.hpp"
#include "libggg/arena/sylvan_session.hpp"
#include "libggg/arena/sylvan_test_session.hpp"
#include "libggg/arena/symbolic_arena.hpp"
#include "libggg/parity/solvers/recursive_arena.hpp"
#include <boost/test/unit_test.hpp>
#include <cstddef>
#include <cstdint>
#include <random>
#include <set>
#include <stdexcept>
#include <string>
#include <utility>
#include <vector>
#include <sylvan_int.h> // Sylvan internals: the maximum table and cache sizes
#include <sylvan_obj.hpp>

using ggg::arena::cube;
using ggg::arena::ExplicitArena;
using ggg::arena::RoundArena;
using ggg::arena::SylvanSession;
using ggg::arena::SymbolicArena;
using ggg::arena::Vertex;
using ggg::arena::VertexSet;
using ggg::test::session;

namespace {

template <typename Set>
std::vector<Vertex> members(const Set &set) {
    std::vector<Vertex> result;
    set.for_each([&](Vertex v) { result.push_back(v); });
    return result;
}

template <typename EdgeSet>
std::set<std::pair<Vertex, Vertex>> edges(const EdgeSet &moves) {
    std::set<std::pair<Vertex, Vertex>> result;
    moves.for_each([&](Vertex from, Vertex to) { result.emplace(from, to); });
    return result;
}

// Random game on 1 .. 40 vertices (ids beyond a power of two included), out-degree 1 .. 3.
ExplicitArena random_arena(std::mt19937 &gen) {
    const auto n = 1 + static_cast<std::size_t>(gen() % 40);
    std::vector<int> owners(n);
    std::vector<std::size_t> offsets{0};
    std::vector<Vertex> succ;
    for (std::size_t v = 0; v < n; ++v) {
        owners[v] = static_cast<int>(gen() % 2);
        for (auto k = 1 + (gen() % 3); k > 0; --k) {
            succ.push_back(static_cast<Vertex>(gen() % n));
        }
        offsets.push_back(succ.size());
    }
    return {std::move(owners), std::move(offsets), std::move(succ)};
}

// The same random subset of the vertices of @p within, in both representations.
std::pair<VertexSet, SymbolicArena::Set> random_subset(std::mt19937 &gen, const ExplicitArena &game,
                                                       const SymbolicArena &symbolic, const VertexSet &within,
                                                       unsigned one_in) {
    auto set = game.empty_set();
    auto symbolic_set = symbolic.empty_set();
    within.for_each([&](Vertex v) {
        if (gen() % one_in == 0) {
            set.insert(v);
            symbolic_set.insert(v);
        }
    });
    return {std::move(set), std::move(symbolic_set)};
}

} // namespace

BOOST_AUTO_TEST_SUITE(SymbolicArenaTests)

BOOST_AUTO_TEST_CASE(SessionRunsOnLaceWorker) {
    double count = 0;
    session().run([&] { count = (sylvan::Bdd::bddVar(0) + sylvan::Bdd::bddVar(1)).SatCount(2); });
    BOOST_CHECK_EQUAL(count, 3);
    BOOST_CHECK_THROW(session().run([] { throw std::runtime_error("inside"); }), std::runtime_error);
    BOOST_CHECK_THROW(SylvanSession(64), std::logic_error);
}

// Sylvan sizes its table and cache in powers of two; sizes() takes 4:1 over 2:1 where that doubles the table.
BOOST_AUTO_TEST_CASE(SessionSizesUseTheCap) {
    const auto at_5120 = SylvanSession::sizes(5120); // 2:1 gives only 2^26 nodes and 2^25 entries, 2.6 GiB
    BOOST_CHECK_EQUAL(at_5120.table_ratio, 2);
    BOOST_CHECK_EQUAL(at_5120.table, std::size_t{1} << 27);
    BOOST_CHECK_EQUAL(at_5120.cache, std::size_t{1} << 25);
    BOOST_CHECK_EQUAL(SylvanSession::sizes(5400).table_ratio, 1); // 2:1 reaches 2^27 nodes itself
    BOOST_CHECK_EQUAL(SylvanSession::sizes(1024).table_ratio, 1); // the default is unchanged
    for (std::size_t mib = 16; mib <= 65536; ++mib) {
        const auto sizes = SylvanSession::sizes(mib);
        const std::size_t bytes = sizes.table * 24 + sizes.cache * 36;
        BOOST_REQUIRE(bytes < mib << 20 && 2 * bytes >= mib << 20);
    }
}

// Sylvan takes the sizes that sizes() predicts: guards its copy of Sylvan's rule against an upgrade.
BOOST_AUTO_TEST_CASE(SessionGivesSylvanItsSizes) {
    std::size_t table = 0;
    std::size_t cache = 0;
    session().run([&] {
        table = sylvan::llmsset_get_max_size(sylvan::nodes);
        cache = sylvan::cache_getmaxsize();
    });
    const auto expected = SylvanSession::sizes(ggg::test::SESSION_MEMORY_MIB);
    BOOST_CHECK_EQUAL(table, expected.table);
    BOOST_CHECK_EQUAL(cache, expected.cache);
}

// On random games and subgames, cpre, the attractor and moves() agree with the explicit arena.
BOOST_AUTO_TEST_CASE(MatchesExplicitArena) {
    session().run([] {
        std::mt19937 gen(7);
        for (int round = 0; round < 200; ++round) {
            const auto game = random_arena(gen);
            const SymbolicArena symbolic(game);
            BOOST_REQUIRE((members(symbolic.full_set()) == members(game.full_set())));
            for (const int player : {0, 1}) {
                BOOST_REQUIRE((members(symbolic.owned_by(player)) == members(game.owned_by(player))));
            }

            const auto [within, symbolic_within] = random_subset(gen, game, symbolic, game.full_set(), round % 2 + 1);
            const auto [x, symbolic_x] = random_subset(gen, game, symbolic, within, 3);
            const int player = round % 3 == 0 ? 1 : 0;

            BOOST_CHECK((members(symbolic.cpre(player, symbolic_x, symbolic_within)) ==
                         members(game.cpre(player, x, within))));

            auto strategy = symbolic.empty_edges();
            const auto attr = compute_attractor(symbolic, symbolic_x, player, symbolic_within, &strategy);
            const auto explicit_attr = compute_attractor(game, x, player, within);
            BOOST_CHECK((members(attr) == members(explicit_attr)));
            // The strategy: every move of player's attracted vertices that goes down a layer, so it is non-empty
            // exactly on them, and each is an edge into the attractor.
            std::set<Vertex> domain;
            for (const auto &[from, to] : edges(strategy)) {
                domain.insert(from);
                BOOST_CHECK(explicit_attr.contains(to) && game.owner(from) == player && !x.contains(from));
            }
            std::set<Vertex> expected_domain;
            explicit_attr.for_each([&](Vertex v) {
                if (game.owner(v) == player && !x.contains(v)) {
                    expected_domain.insert(v);
                }
            });
            BOOST_CHECK((domain == expected_domain));

            // moves(): all moves of player's vertices in within into x; the explicit one picks one of them.
            std::set<std::pair<Vertex, Vertex>> expected;
            within.for_each([&](Vertex v) {
                for (const Vertex w : game.successors(v)) {
                    if (game.owner(v) == player && x.contains(w)) {
                        expected.emplace(v, w);
                    }
                }
            });
            auto symbolic_moves = symbolic.moves(player, symbolic_within, symbolic_x);
            const auto all = edges(symbolic_moves);
            BOOST_CHECK((all == expected));
            std::set<Vertex> explicit_domain;
            for (const auto &move : edges(game.moves(player, within, x))) {
                BOOST_CHECK(all.contains(move));
                explicit_domain.insert(move.first);
            }
            std::set<Vertex> symbolic_domain;
            for (const auto &move : all) {
                symbolic_domain.insert(move.first);
            }
            BOOST_CHECK((explicit_domain == symbolic_domain));

            // restrict_to keeps exactly the moves from the domain.
            symbolic_moves.restrict_to(symbolic_x);
            std::erase_if(expected, [&](const auto &move) { return !x.contains(move.first); });
            BOOST_CHECK((edges(symbolic_moves) == expected));
        }
    });
}

// On random labels (few and many values) and random subsets, max_label over the bits of the labels agrees with
// max_label over per-value sets and with the explicit arena's flat array.
BOOST_AUTO_TEST_CASE(LabelBitsMatchExplicitArena) {
    session().run([] {
        std::mt19937 gen(13);
        for (int round = 0; round < 200; ++round) {
            const auto game = random_arena(gen);
            const SymbolicArena symbolic(game);
            std::vector<int> labels(game.num_vertices());
            const unsigned values = round % 4 == 0 ? 1 : 1 + (gen() % 300);
            for (auto &label : labels) {
                label = static_cast<int>(gen() % values);
            }
            const auto [within, symbolic_within] = random_subset(gen, game, symbolic, game.full_set(), round % 3 + 1);
            if (within.empty()) {
                continue;
            }
            const auto [top, top_set] = ggg::arena::max_label(game, labels, within);
            const auto [top_bits, top_set_bits] = ggg::arena::max_label(symbolic, ggg::arena::label_bits(symbolic, labels), symbolic_within);
            const auto [top_sets, top_set_sets] =
                ggg::arena::max_label(symbolic, ggg::arena::label_sets(symbolic, labels), symbolic_within);
            BOOST_CHECK_EQUAL(top_bits, top);
            BOOST_CHECK_EQUAL(top_sets, top);
            BOOST_CHECK((members(top_set_bits) == members(top_set)));
            BOOST_CHECK((members(top_set_sets) == members(top_set)));
        }
    });
}

// Labels as per-value sets, Zielonka's algorithm and the solution with a positional strategy agree with the
// explicit arena on random parity games.
BOOST_AUTO_TEST_CASE(LabelsAndSolutionMatchExplicitArena) {
    using ggg::parity::graph::Graph;
    session().run([] {
        std::mt19937 gen(11);
        for (int round = 0; round < 200; ++round) {
            const int n = 1 + static_cast<int>(gen() % 40);
            Graph graph;
            for (int v = 0; v < n; ++v) {
                ggg::parity::graph::add_vertex(graph, std::to_string(v), static_cast<int>(gen() % 2),
                                               static_cast<int>(gen() % 6));
            }
            for (int v = 0; v < n; ++v) {
                for (int k = 1 + static_cast<int>(gen() % 3); k > 0; --k) {
                    ggg::parity::graph::add_edge(graph, v, gen() % n, "");
                }
            }
            const auto game = ggg::arena::make_arena(graph);
            const SymbolicArena symbolic(game);
            const auto priority = ggg::arena::vertex_labels(graph, [](const auto &p) { return p.priority; });
            const auto priorities = ggg::arena::label_sets(symbolic, priority);

            const auto [within, symbolic_within] = random_subset(gen, game, symbolic, game.full_set(), 2);
            if (!within.empty()) {
                const auto [top, top_set] = ggg::arena::max_label(game, priority, within);
                const auto [symbolic_top, symbolic_top_set] = ggg::arena::max_label(symbolic, priorities, symbolic_within);
                BOOST_CHECK_EQUAL(top, symbolic_top);
                BOOST_CHECK((members(top_set) == members(symbolic_top_set)));
            }

            auto explicit_strategy = game.empty_edges();
            const auto explicit_won = ggg::parity::zielonka(game, priority, game.full_set(), explicit_strategy);
            auto strategy = symbolic.empty_edges();
            const auto won = ggg::parity::zielonka(symbolic, priorities, symbolic.full_set(), strategy);
            BOOST_CHECK((members(won[0]) == members(explicit_won[0])));
            BOOST_CHECK((members(won[1]) == members(explicit_won[1])));
            ggg::arena::NoStrategy no_strategy; // regions only, as on arenas without moves
            const auto won_only = ggg::parity::zielonka(symbolic, priorities, symbolic.full_set(), no_strategy);
            BOOST_CHECK((members(won_only[0]) == members(explicit_won[0])));
            BOOST_CHECK((members(won_only[1]) == members(explicit_won[1])));

            // One move per vertex owned by its winner, along an edge that stays in its region.
            const auto solution = ggg::arena::make_rs_solution<ggg::solutions::RSSolution<Graph>>(graph, won, strategy);
            for (int v = 0; v < n; ++v) {
                const int winner = solution.get_winning_player(v);
                BOOST_CHECK(explicit_won[winner].contains(v));
                BOOST_CHECK_EQUAL(solution.has_strategy(v), graph[v].player == winner);
                if (solution.has_strategy(v)) {
                    const auto to = solution.get_strategy(v);
                    BOOST_CHECK(boost::edge(v, to, graph).second && explicit_won[winner].contains(to));
                }
            }
        }
    });
}

// Random round games (u, c and state bits, random valid states and σ) against the explicit arena with the same
// vertex ids: environment position x -> controller positions (x, u) -> environment positions σ(x, u, c); unused ids
// loop. cpre and the attractor in random subgames and in the whole arena, and Zielonka's regions agree.
BOOST_AUTO_TEST_CASE(RoundArenaMatchesExplicitArena) {
    using sylvan::Bdd;
    session().run([] {
        std::mt19937 gen(17);
        for (int round = 0; round < 300; ++round) {
            const auto u_bits = static_cast<std::uint32_t>(gen() % 3);
            const auto c_bits = static_cast<std::uint32_t>(gen() % 3);
            const auto x_bits = 1 + static_cast<std::uint32_t>(gen() % 3);
            const Vertex num_u = Vertex{1} << u_bits, num_c = Vertex{1} << c_bits, num_x = Vertex{1} << x_bits;
            const RoundArena::Layout layout{u_bits, x_bits, round % 3 != 0};
            // Vertex ids [k | u | x] or [k | x | u].
            const auto environment = [&](Vertex x) { return layout.inputs_first ? x : x * num_u; };
            const auto controller = [&](Vertex x, Vertex u) {
                return (num_u * num_x) + (layout.inputs_first ? (u * num_x) + x : (x * num_u) + u);
            };
            const auto x_variable = [&](std::uint32_t i) { return layout.x_variable(i); };
            const auto u_variable = [&](std::uint32_t j) { return layout.u_variable(j); };
            const auto c_variable = [](std::uint32_t j) { return (2 * j) + 1; };

            std::vector<Vertex> valid; // a random non-empty set of valid states, or all
            for (Vertex x = 0; x < num_x; ++x) {
                if (round % 2 == 0 || gen() % 3 != 0 || (x + 1 == num_x && valid.empty())) {
                    valid.push_back(x);
                }
            }
            auto states = Bdd::bddZero();
            for (const Vertex x : valid) {
                states += cube(x, x_bits, x_variable);
            }
            const Vertex n = 2 * num_u * num_x;
            std::vector<int> owners(n, 0);
            std::vector<std::vector<Vertex>> successors(n);
            std::vector<Bdd> next(x_bits, Bdd::bddZero());
            for (Vertex v = 0; v < n; ++v) {
                successors[v] = {v}; // unused ids loop
            }
            for (Vertex x = 0; x < num_x; ++x) {
                owners[environment(x)] = 1;
                successors[environment(x)].clear();
                for (Vertex u = 0; u < num_u; ++u) {
                    successors[environment(x)].push_back(controller(x, u));
                    successors[controller(x, u)].clear();
                    for (Vertex c = 0; c < num_c; ++c) {
                        const Vertex target = valid[gen() % valid.size()];
                        successors[controller(x, u)].push_back(environment(target));
                        const auto letter = cube(x, x_bits, x_variable) * cube(u, u_bits, u_variable) *
                                            cube(c, c_bits, c_variable);
                        for (std::uint32_t i = 0; i < x_bits; ++i) {
                            if (((target >> (x_bits - 1 - i)) & 1U) != 0) {
                                next[i] += letter;
                            }
                        }
                    }
                }
            }
            std::vector<std::size_t> offsets{0};
            std::vector<Vertex> succ;
            for (const auto &out : successors) {
                succ.insert(succ.end(), out.begin(), out.end());
                offsets.push_back(succ.size());
            }
            const ExplicitArena game(std::move(owners), std::move(offsets), std::move(succ));
            sylvan::BddMap substitution;
            for (std::uint32_t i = 0; i < x_bits; ++i) {
                substitution.put(x_variable(i), next[i]);
            }
            std::vector<std::uint32_t> c_variables;
            for (std::uint32_t j = 0; j < c_bits; ++j) {
                c_variables.push_back(c_variable(j));
            }
            const RoundArena rounds(layout, states, substitution, sylvan::BddSet::fromVector(c_variables));
            BOOST_REQUIRE_EQUAL(rounds.num_vertices(), n);
            auto all = game.empty_set(), starts = game.empty_set();
            for (const Vertex x : valid) {
                all.insert(environment(x));
                starts.insert(environment(x));
                for (Vertex u = 0; u < num_u; ++u) {
                    all.insert(controller(x, u));
                }
            }
            BOOST_REQUIRE((members(rounds.full_set()) == members(all)));
            BOOST_REQUIRE((members(rounds.positions(Bdd::bddOne())) == members(all)));
            BOOST_REQUIRE((members(rounds.environment_positions(Bdd::bddOne())) == members(starts)));

            const auto to_rounds = [&](const VertexSet &set) {
                auto result = rounds.empty_set();
                set.for_each([&](Vertex v) { result.insert(v); });
                return result;
            };
            auto within = game.empty_set(), x = game.empty_set();
            all.for_each([&](Vertex v) {
                if (gen() % 4 != 0) {
                    within.insert(v);
                    if (gen() % 2 == 0) {
                        x.insert(v);
                    }
                }
            });
            for (const auto &subgame : {within, all}) {
                auto target = x;
                target &= subgame;
                for (const int player : {0, 1}) {
                    BOOST_CHECK((members(rounds.cpre(player, to_rounds(target), to_rounds(subgame))) ==
                                 members(game.cpre(player, target, subgame))));
                    BOOST_CHECK((members(compute_attractor(rounds, to_rounds(target), player, to_rounds(subgame))) ==
                                 members(compute_attractor(game, target, player, subgame))));
                }
            }

            std::vector<int> priority(n); // by state, the same for both positions of a round
            for (Vertex x = 0; x < num_x; ++x) {
                const int p = static_cast<int>(gen() % 6);
                priority[environment(x)] = p;
                for (Vertex u = 0; u < num_u; ++u) {
                    priority[controller(x, u)] = p;
                }
            }
            auto explicit_strategy = game.empty_edges();
            const auto explicit_won = ggg::parity::zielonka(game, priority, all, explicit_strategy);
            ggg::arena::NoStrategy no_strategy;
            const auto won =
                ggg::parity::zielonka(rounds, ggg::arena::label_sets(rounds, priority), rounds.full_set(), no_strategy);
            BOOST_CHECK((members(won[0]) == members(explicit_won[0])));
            BOOST_CHECK((members(won[1]) == members(explicit_won[1])));
        }
    });
}

// x' = u xor c: the controller, picking second, always reaches x = 1 (or x = 0); the environment never forces
// x = 0. Priority 1 on x = 1: the controller wins (it keeps x = 0); with x' = u instead, the environment wins.
BOOST_AUTO_TEST_CASE(RoundArenaInputOrder) {
    using sylvan::Bdd;
    session().run([] {
        const RoundArena::Layout layout{1, 1, true};
        const auto u = Bdd::bddVar(layout.u_variable(0)), c = Bdd::bddVar(1);
        sylvan::BddMap next;
        next.put(layout.x_variable(0), (u * !c) + (!u * c));
        const RoundArena rounds(layout, Bdd::bddOne(), next, sylvan::BddSet(c));
        // Ids [k | u | x]: environment positions 0 and 1 (x), controller positions 4 + 2u + x.
        const auto set = [](Vertex v) {
            ggg::arena::BddSet result(Bdd::bddZero(), 3);
            result.insert(v);
            return result;
        };
        const auto all = rounds.full_set();
        BOOST_CHECK((members(compute_attractor(rounds, set(1), 0, all)) == members(all)));
        BOOST_CHECK((members(compute_attractor(rounds, set(0), 1, all)) == std::vector<Vertex>{0}));

        const auto x = Bdd::bddVar(layout.x_variable(0));
        const auto game = [&](const Bdd &next_x) {
            sylvan::BddMap moves;
            moves.put(layout.x_variable(0), next_x);
            ggg::arena::RoundGame result{RoundArena(layout, Bdd::bddOne(), moves, sylvan::BddSet(c)), {}, set(1)};
            result.priorities.emplace(0, result.arena.positions(!x));
            result.priorities.emplace(1, result.arena.positions(x));
            return result;
        };
        BOOST_CHECK_EQUAL(ggg::arena::initial_winner(game((u * !c) + (!u * c))), 0);
        BOOST_CHECK_EQUAL(ggg::arena::initial_winner(game(u)), 1);
    });
}

// The reachability example of the API overview runs on the symbolic arena by changing its arena type.
BOOST_AUTO_TEST_CASE(ReachabilityExample) {
    session().run([] {
        BOOST_CHECK(reachability::player0_wins<SymbolicArena>(reachability::example_game(true)));
        BOOST_CHECK(!reachability::player0_wins<SymbolicArena>(reachability::example_game(false)));
    });
}

BOOST_AUTO_TEST_SUITE_END()
