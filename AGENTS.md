# IMCE repository instructions

These instructions apply to the whole repository. `CLAUDE.md` carries the same
rules for Claude. If this file and `docs/PLAN.md` disagree, the plan wins.

## Before any work

1. Read `docs/PLAN.md`. Sections 0, 2, 5 and 9 are binding.
2. Read `docs/AGENT_GUIDE.md`. Before writing code or documentation, read
   `docs/CODING_STANDARD.md` and `docs/DOCUMENTATION_STANDARD.md`.
3. Read your work unit, `docs/tasks/<ID>.md`, and every file it lists under
   Context.
4. State the unit ID. If the unit file or its acceptance tests are missing,
   stop and ask. Do not invent them.

## Roles

The lead specifies, approves and merges. Claude implements, tests and
records. Codex reviews and refines within scope. Follow PLAN section 9
for exceptions, revision-bound CI and independent review of corrections.

## Rules

- Work on one unit at a time, and only inside the paths the unit lists.
- Separate units by branch, not by folder. Work in the shared development
  workspace, one assistant at a time. Before switching branches run
  `tools/task.sh workspace` and stop if it refuses (AGENT_GUIDE section 13).
- Save every review as a report bound to its base and head SHAs, outside
  the repository, and post it on the pull request (AGENT_GUIDE section 7).
- Write the acceptance tests from the unit file before the implementation.
  Expected values come from the unit, an exact solution or exported reference
  data. Never derive them from the code under test.
- Never weaken, skip or delete a test to make a change pass. An unexpected
  skipped test is a failure.
- Code follows the coding standard. Every public declaration is documented
  as the documentation standard says, with no filler text.
- A layer includes and links only the layers below it:
  `foundation` < `kernels` < `solvers` < `engine`.
- CUDA-specific and vendor-specific code lives only in `foundation/`.
- No build dependency on any `asc-*` or `Mde*` repository. Copy with
  attribution, as the port map says, and add the entry to `NOTICE`.
- No third-party dependency that is not listed in `docs/dependencies.json`.
- A change to a decision, the scope, a layer rule, a contract schema, the
  dependency list or the port map needs a decision record in `docs/decisions/`
  that the lead has accepted. Draft it as `Proposed` and stop.
- Never merge or tag. Do not commit or push, except in an autonomous run
  the lead started or under a specific lead mandate. Follow ADRs 0008 and
  0010 for publication. Do not edit `docs/PLAN.md` outside its Status columns and progress
  log.
- Do not mark anything `Done`. The implementer sets `In review`; `Done` is set
  at the Record step, with evidence, after the lead has merged.
- If the unit is ambiguous, contradicts the plan, or needs a decision that
  belongs to the lead, stop and ask.

## Finish

End every session with the report described in `docs/AGENT_GUIDE.md`: what was
done, the evidence, what is not done, and open questions.
