#include "libggg/arena/attractor.hpp"
#include "libggg/arena/solution.hpp"
#include "libggg/arena/sylvan_session.hpp"
#include "libggg/arena/symbolic_arena.hpp"
#include "libggg/parity/solvers/recursive_arena.hpp"
#include <boost/test/unit_test.hpp>
#include <random>
#include <set>
#include <stdexcept>
#include <string>
#include <utility>
#include <vector>
#include <sylvan_obj.hpp>

using ggg::arena::ExplicitArena;
using ggg::arena::SylvanSession;
using ggg::arena::SymbolicArena;
using ggg::arena::Vertex;
using ggg::arena::VertexSet;

namespace {

// One Sylvan session for all symbolic tests: Sylvan is a process-wide singleton.
const SylvanSession &session() {
    static const SylvanSession instance(1024);
    return instance;
}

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
            const auto solution = ggg::arena::make_rs_solution(graph, won, strategy);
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

BOOST_AUTO_TEST_SUITE_END()
