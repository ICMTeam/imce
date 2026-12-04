# 0008. Autonomous runs

| | |
|---|---|
| Status | Accepted |
| Date | 2026-12-04 |
| Unit | S4.2 |
| Supersedes | none |

## Context

- PLAN.md section 9.1 gives the lead two of the five steps: specify (1) and
  review, then merge or return (4). The assistants hold implement (2),
  verify (3) and record (5).
- Until now the lead also ran every command between the steps: commit,
  push, open the pull request, start the verifier, start the record. The
  instruction files told the assistants not to commit or push.
- On 4 December 2026 the lead asked for Claude Code to run in auto mode,
  without permission questions, and for a prompt that lets Claude and Codex
  proceed by themselves.
- The plan's risk 2 is "plausible but wrong code". Its safeguards are tests
  written from references, a second assistant as checker, and the lead's
  review. Units depend on each other, so a unit that is wrong and merged is
  built upon.

## Options

| Option | For | Against |
|---|---|---|
| A. As before: the lead runs every command | Nothing changes | The lead is needed many times per unit, for steps that need no judgment |
| B. Autopilot up to the pull request; the lead merges | The lead is needed once per unit, for the step that needs judgment. The plan's section 9.1 is unchanged. | A chain of dependent units still advances one merge at a time |
| C. Autopilot also merges when Codex accepts and the checks pass | Chains of units run unattended | Removes the lead's review, one of the three safeguards against risk 2. Changes section 9.1, step 4. An error is built upon before anyone has read it. |

## Decision

Option B.

In an autonomous run, started by the lead with `tools/task.sh autopilot` or
`/autopilot`, an assistant may:

1. commit on a unit branch, only through `tools/task.sh commit`, which
   refuses a change outside the unit's `paths`;
2. push the unit branch and open its pull request;
3. start the verifier, post its report on the pull request, and apply its
   findings, at most twice per unit;
4. after the lead has merged a unit, write its evidence record, commit it
   on `main` through `tools/task.sh commit`, and push `main`.

In no run may an assistant: merge; tag; rebase or force-push; push to `main`
anything but a record commit; set a decision record to `Accepted`; change a
unit's goal, specification, acceptance tests, paths or dependencies; start a
unit whose lead input is missing; exceed two units in flight; or use
`IMCE_FORCE`.

Outside an autonomous run nothing changes: an implementer leaves its change
in the working tree and the lead commits.

Claude Code runs in auto mode for `implement`, `record` and `autopilot`. The
rules above that can be written as permission rules are in the `deny` list
of `.claude/settings.json`, which holds in every mode.

## Consequences

- The lead's part of a unit becomes: read the unit file before it starts;
  read the pull request, Codex's report and the checks; merge or comment.
- With merging left to the lead and two units in flight at most, one run
  yields at most two new pull requests. Progress along a chain of dependent
  units is paced by the lead's merges. This is intended.
- `git push origin main` is no longer denied, because the record step needs
  it. What reaches `main` by that path is limited by `tools/task.sh commit`
  on `main`, which accepts only the evidence record, the unit file, the
  index and PLAN.md. This is a guard in the repository's own tools, not an
  enforcement by GitHub. If the organisation's plan enforces branch rules on
  private repositories, add one that allows only the lead to merge.
- The permission rules and auto mode reduce mistakes. They are not a
  sandbox. The lead still reads every diff before it is merged.
- To revisit at gate M0: whether Option C should be allowed for units the
  lead marks beforehand as safe to merge unread, such as documentation-only
  units. It would need a new decision record that supersedes this one and
  changes PLAN.md section 9.1.

## Verification

- `tools/task.sh autopilot` refuses to start unless this record is
  `Accepted` (unit S4.2, tests T2 and T3).
- The `deny` list contains `git merge`, `gh pr merge`, `git tag` and
  `git commit` (test T7).
- The autopilot prompt lists each forbidden act under "What you never do"
  (test T8).
- After each run, the lead can check that nothing was merged:
  `gh pr list --state merged --search "merged:>=<date>"` shows only pull
  requests the lead merged.
