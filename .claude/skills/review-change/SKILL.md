---
name: review-change
description: Run the independent reviews on a drafted change before it is committed or proposed - the minimal-change, performance and solver-correctness reviewer agents in parallel - then consolidate their findings. Use after drafting any change to this repository and before showing it to the user for approval.
---

# Reviewing a drafted change

Each change is one logical step, developed on its own branch and proposed as its own pull request. A bug fix includes a regression game in `tests/regressions/<game type>/` that fails on `main`. After the first draft builds and `ctest --output-on-failure` passes, review it as follows.

1. **Fix the range to review.** Use the branch's diff against its base, for example `git diff main...HEAD` for committed work, or `git status` plus `git diff HEAD` for uncommitted work (new untracked files do not appear in the diff and must be read directly). Write a one-paragraph statement of the change's *goal* (what problem it solves, which issue), not of your reasoning about it.

2. **Pick the reviewers.**
   - `minimal-change-reviewer`: always.
   - `solver-correctness-reviewer`: when the change touches a solver, `include/libggg/graphs/`, `include/libggg/solutions/`, `include/libggg/strategy/`, the solver wrapper, parsing, or the solver checks.
   - `performance-reviewer`: when the change touches a solver, graph or solution data structures, parsing, or anything on a solver's hot path.
   - Changes to docs, CI or `.claude/` only need the first.
   - Models are set in each agent's front matter to keep cost proportionate: `minimal-change-reviewer` runs on Haiku, `performance-reviewer` on Sonnet, and `solver-correctness-reviewer` inherits the session's model, since finding counterexamples needs the strongest reasoning. Don't override them per call.

3. **Spawn them in parallel**, in a single message, with the Agent tool. Give each the same brief: the goal statement, the diff range (and any untracked new files) and the repository path. Do not pass along your own assessment of the change or of where problems might be; independent reviews are the point.

4. **Consolidate.** For each finding decide: apply, apply in a different form, or decline with a reason. Findings about pre-existing problems outside the change's scope become notes for a later pull request, not edits now. Apply the accepted ones, rebuild and rerun the tests. If an applied change is substantial, rerun the affected reviewer once.

5. **Present to the user before committing**: the diff, a short summary of each reviewer's findings, and what was applied or declined and why. Commit and open the pull request only after the user approves.
