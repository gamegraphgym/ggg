# Parity Game Test Suite

This directory contains 90 parity games, `test000.dot` to `test089.dot`, with 10, 20, …, 60 vertices (15 games per size), and `word-boundary.dot`, whose 65th vertex is the first in the second 64-bit word of a vertex set. The solver checks run them all.

`large/` holds `test090.dot` to `test149.dot`, with 70, 80, …, 100 vertices, for benchmarking; the solver checks do not read it.

`aiger/` and `hoa/` hold parity games given as SYNTCOMP AIGER safety games and extended-HOA automata, for the solvers that read them (see their READMEs).

## Format

Each `.dot` file contains a parity game in Graphviz DOT format with the following vertex attributes:
- `name`: Human-readable vertex identifier (e.g., "v0", "v1", etc.)
- `player`: Owning player (0 or 1)
- `priority`: Priority value for the parity condition

## Usage

These games can be used for:
- Testing parity game solvers
- Benchmarking solver performance
- Validating solver correctness
- Educational purposes
