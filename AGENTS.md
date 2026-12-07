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

Before ADR 0015 is effective, the lead specifies, approves and merges.
Claude implements and records. Codex reviews and refines. Explicit lead
mandates apply. After adoption use the delegated roles in PLAN 9.1.

## Rules

- Work on one unit at a time, and only inside the paths the unit lists.
- Separate units by branch, not by folder. Work in the shared development
  workspace, one assistant at a time. Check before switching (guide §13).
  On the GPU host never invoke a skill or command using candidate tools.
  Use an approved external dispatcher, or manual Git and trusted CI.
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
- Before adoption, draft any change listed in PLAN 9.5 as Proposed for the
  lead to approve. Limit PLAN edits to Status/log unless explicitly mandated. After
  adoption use ADR 0015 for technical decisions and lead-owned matters.
- Run candidate code only in trusted hosted CI or an independently approved
  disposable worker, including launchers and checkers (ADR 0010).
- Never merge, tag or bypass a permission control. Commit or push only in
  a lead-started autonomous run or under a lead mandate (ADRs 0008, 0010).
- Do not mark anything `Done`. The implementer sets `In review`; `Done` is set
  at the Record step, with evidence, after the lead has merged.
- Until adoption ask the lead about ambiguous or conflicting requirements.
  After adoption resolve technical questions by evidence under ADR 0015.

## Finish

End every session with the report described in `docs/AGENT_GUIDE.md`: what was
done, the evidence, what is not done, and open questions.
