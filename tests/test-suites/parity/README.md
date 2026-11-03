# Parity Game Test Suite

This directory contains 150 parity games, `test000.dot` to `test149.dot`, with 10, 20, …, 100 vertices (15 games per size).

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
