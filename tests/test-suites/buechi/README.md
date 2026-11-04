# Büchi Game Test Suite

Parity games with priorities 0 and 1 (player 1 wins by visiting priority 1, accepting, infinitely often): 90 games, `buechi_test000.gv` to `buechi_test089.gv`, with 10, 20, …, 60 vertices (15 games per size), and `word-boundary-a.gv` and `word-boundary-b.gv`, whose 65th vertex is the first in the second 64-bit word of a vertex set. The solver checks run them all.

`large/` holds `buechi_test090.gv` to `buechi_test149.gv`, with 70, 80, …, 100 vertices, for benchmarking; the solver checks do not read it.
