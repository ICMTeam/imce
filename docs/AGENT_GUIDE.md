# Agent guide

How a unit of work moves from specification to record. This guide implements
section 9 of [PLAN.md](PLAN.md). Its ADR 0015 role changes take effect
only on authorised adoption in main. Until then use the current base
policy and explicit lead mandates.

## 1. Packages and units

- A **work package** is a row in PLAN.md section 8, for example `S3`.
- A **work unit** is one to three days of a package, for example `S3.2`. Each
  unit is one file, `docs/tasks/S3.2.md`, and one pull request.
- A gate has units too, named after the gate: `M0.1`.

The unit file is the whole specification. A session starts from the files in
this repository and nothing else. If something needed is not written down, it
is missing: stop and ask.

## 2. The unit file

Front matter (checked by `tools/check_tasks.py`):

| Key | Meaning |
|---|---|
| `id` | Unit ID, equal to the file name |
| `package` | Package or gate ID in PLAN.md |
| `title` | Short title |
| `layer` | `repository`, `foundation`, `kernels`, `solvers`, `engine` or `external` |
| `size_days` | Planned size, at most 3 |
| `week` | Planned week or weeks, for example `W2` or `W2-W3` |
| `depends_on` | Units that must be `Done` first |
| `needs_decisions` | Optional. Decision records that must be effective on trusted main first |
| `hold` | Optional. A reason in words why the unit may not start, such as a deferral or a missing authorisation. The owner of the reason removes it: the lead for an authorisation or scope, Claude and Codex for a technical reason (ADR 0015) |
| `implementer` | `claude` (Opus 5.5), `codex` or `lead` |
| `network` | `true` if the session needs network access |
| `paths` | The only paths the unit may create or change |
| `status` | `Not started`, `In progress`, `In review`, `Done` or `Cut` |

Sections, in this order: **Goal**, **Context**, **Specification**,
**Acceptance tests**, **Out of scope**, **Evidence to report**. A unit that
needs something only the lead can give (an authorisation, an account, a
device run, spending, an external agreement; ADR 0015) also has **Lead
inputs**. Technical choices belong in the Specification, not there.

## 3. Life of a unit

Follow the seven steps and primary owners in PLAN section 9.1. Claude
sets the unit In progress during implementation and In review at handoff.
It stays In review through corrections, CI and lead merge. Claude records
Done after the evidence checks in section 8. Record any lead-authorised
role exchange in the unit file.

A unit is **in flight** from its start until its valid Record is merged
into `main`, including failed or paused work: every unit `In progress`
or `In review`, and every open local unit branch whose unit is not
`Done` or `Cut`. A merged but unrecorded unit is still in flight. So is
a unit whose Record says `Done` on a local or remote record branch that
the lead has not merged: `Done` counts only when `origin/main` (or `main`
without a remote) says so, and a status that `main` already shows as
started or `Done` counts on an older branch too. At most two units may
be in flight. `python3 tools/check_tasks.py --in-flight`, `--ready`,
`--status` and `--can-start` apply this one rule; `tools/task.sh status`
lists the open branches as well, and `tools/task.sh start` refuses a
third. Delete a unit branch after its merge.

## 4. Naming

| Thing | Form | Example |
|---|---|---|
| Branch | lower-case unit ID, a hyphen, a slug | `s3.2-architecture-tests` |
| Commit subject | unit ID, colon, summary | `S3.2: add layer dependency tests` |
| Pull request title | same as the commit subject | `S3.2: add layer dependency tests` |
| Decision record | four digits and a slug | `docs/decisions/0003-third-party-libraries.md` |
| Evidence record | unit ID | `docs/evidence/S3.2.md` |

## 5. Rules while implementing

All dispatcher examples, including slash skills for implement, status
and Record, require an approved executable outside the candidate on the
GPU host. While that installation is unavailable, do not invoke those
skills there. Use system Git for static inspection, manual supervised
publication under ADR 0010 and trusted hosted CI for execution.

1. Start through `tools/task.sh implement <ID>` or `start <ID>`. It checks
   that every unit in `depends_on` is `Done`, that every decision in
   `needs_decisions` is `Accepted`, and that no more than two units are in
   flight. For formal checks establish current origin/main from the trusted
   repository before invoking the approved checker. The checker reads the
   local tracking ref. The trusted dispatcher refreshes it first. An
   offline result alone cannot authorise a start. If it refuses, stop.
2. Write the acceptance tests first, from the unit file. Code follows
   `CODING_STANDARD.md`; public declarations and documents follow
   `DOCUMENTATION_STANDARD.md`.
3. Change only the paths in `paths`; `python3 tools/check_scope.py <ID>`
   checks it in the approved worker. On the host use the trusted dispatcher
   and the base specification. If the unit cannot be done inside them, stop and say which
   path is missing.
4. Run every command under Acceptance tests and keep the output. Code of
   the change (builds, tests, scripts, changed tools) runs only through
   trusted hosted CI or an independently approved disposable worker,
   including the launcher and all transitive helpers (ADR 0015 B).
   Commands below assume an approved execution environment. On the GPU
   host inspect candidates only as data using system Git. Log the actual
   tested commit, any integration base/head and the worker identity.
5. A technical question the unit leaves open is decided by evidence and
   recorded (ADR 0015): in the unit's own files if it is minor, as a
   `Proposed` record for review if it is material. Stop only for a
   matter the lead owns, and say what is decided and what the lead must
   do.
6. Do not commit, push, merge or tag unless a lead mandate or an
   autonomous run (section 12) covers it. Never bypass a permission
   control; if one refuses, report the command the lead must run.
7. Set `status: In review` in the unit file, then regenerate the index in the approved worker or update the row
   as data. Do not execute a working-tree helper on the host.

## 6. Report

End the session with this report, and nothing after it:

```text
UNIT: <ID> <title>
RESULT: complete | partial | blocked

DONE
- <what now exists, one line each>

EVIDENCE
- <full tested SHA> <acceptance test ID>: <command> -> <result, with the decisive output line>

NOT DONE
- <anything in the unit that is not finished, and why>

CHANGED PATHS
- <path>

DECISIONS
- <technical decision taken, its evidence and where it is recorded>

FOR THE LEAD
- <only authorisations or permissions the lead must give, each with the command>
```

`complete` means every acceptance test passed as written. If a test was not
run, say so under NOT DONE. Do not describe a test as passing unless you ran
it in this session.

## 7. Verifying

The verifier reads the unit file first and the diff second, and checks:

1. Every acceptance test exists, tests what the unit says, and passes when
   rerun.
2. Expected values come from the unit, an exact solution or reference data,
   not from the implementation.
3. No test was weakened, skipped or deleted.
4. Only paths in `paths` changed.
5. The binding rules hold: layer direction, CUDA only in `foundation/`, no
   reference or unlisted dependency, licence headers, notices for copied
   code; and the change follows `CODING_STANDARD.md` and
   `DOCUMENTATION_STANDARD.md`.
6. Nothing outside the unit's scope was added.
7. Every material technical decision in the change is recorded with its
   evidence (section 9), and every test that ran the change's code ran
   in an approved independent worker.

Codex reviews a clean committed head before editing. It runs the
change's code only in the approved worker and lists every unrun test. End the read-only
report with `VERDICT: accept` or `VERDICT: return`.

**Review reports.** A verdict exists only as a saved report bound to
exact commits; a verdict left only in a session does not count. Every
formal review, by Codex or by Claude, records: repository, unit, pull
request, base SHA, reviewed head SHA, reviewer, date, scope, the
verification actually performed, Critical, Important and Optional
findings, unverified items and the verdict.

- *Local handoff.* `tools/task.sh review <ID>` reviews the committed
  head against the freshly fetched `origin/main` (which must be its
  ancestor), runs
  `codex exec --sandbox read-only --cd <workspace> --output-last-message <file>`,
  adds the header above and saves the report as
  `../imce-reports/<ID>-<short head>-review.md` (`IMCE_REPORTS` changes
  the folder). The name is reserved by creating the file exclusively
  before Codex runs, so an existing report is never overwritten, even by
  an overlapping review: a second review of the same head gets `-2`,
  then `-3`. The report is valid only if it holds exactly one verdict
  line and its last non-blank line is `VERDICT: accept` or
  `VERDICT: return`; otherwise `review` fails and the report stays as
  the record of a failed attempt. The folder is outside the
  repository and shared by every workspace, so the next assistant reads
  the report from there. Write a Claude review to the same folder as
  `<ID>-<short head>-claude-review.md`, with the same header.
- *Formal evidence.* Post the report on the pull request
  (`gh pr comment <PR> --body-file <report>`). That comment is the review
  evidence the lead and the Record cite. No Markdown file is added to the
  repository for a review.

**Re-review.** The first review covers the whole change and the context
it needs. A review after corrections names the previous report
(`IMCE_PREVIOUS_REVIEW=<report> tools/task.sh review <ID>`) and checks,
in order: each previous Critical finding, the corrections since the
previous head, the mathematical and engineering interfaces they touch,
and the regression checks. It reviews the whole change again only when
the corrections change the architecture or the previous base no longer
applies, and says why. Every re-review binds to the new head and its
base.
Codex can then prepare targeted refinements for a separate commit
through the authorised publication path. Changes to mathematics, algorithms, public contracts
or performance-sensitive behaviour are substantive even in a small diff.
Return redesigns to Claude or to the lead for a specification decision.

A new head retires the previous verdict for merging. Review the delta
and renew coverage against the final head. Claude independently reviews
substantive Codex changes there, including their interaction with the
original implementation. Identify which changes each reviewer covers.
CI must pass for that head. Record the actual tested SHA and, for a CI
merge candidate, its base and head. A changed base invalidates evidence
that depended on the earlier integration. Only the lead merges. Apply GETTING_STARTED step 6, including a trusted
base-side scope check and actual publication and merge approvals.

## 8. Recording

After the lead merges, Claude writes `docs/evidence/<ID>.md` from
`docs/evidence/TEMPLATE.md`: the reviewed head and merged commit, who implemented and who
verified, each acceptance test with its command, result and where the result
comes from, the CI runs, and any deviation from the unit file.

Then set `status: Done` in the unit file, regenerate the index, and update the
package's Status in PLAN.md section 8: `In progress` once any of its units has
started, `Done` only when every unit is `Done` and the package's "Done when"
condition is shown in the evidence records.

All of this happens on the branch `<id>-record` that `tools/task.sh
record <ID>` creates from the fetched `origin/main` (section 13). Commit
with `tools/task.sh commit <ID>`, push the branch and open the record
pull request. The lead merges it; `Done` takes effect with that merge.

## 9. Decision records

Any change to the decisions, the scope, the layer rules, a contract schema,
the dependency list or the port map needs a record in `docs/decisions/`,
with problem, alternatives, evidence, decision, rationale, independent
review, and risks and verification status (`0000-template.md`).

- A technical record (ADR 0015, Part A): Claude proposes it, Codex reviews
  it in a saved report on the pull request. The ADR starts Proposed, requests adoption
  with `Accepted on merge`, and is effective only on trusted main after
  independent ACCEPT, authorised publication and lead merge.
  Disagreements are settled by proof, independent experiment, minimal
  prototype or an explicit acceptance criterion. Without enough evidence,
  run a minimal experiment, choose a conservative reversible option, or
  defer the affected unit and continue with independent work.
- A record on a matter the lead owns is drafted `Proposed`; it waits for
  the lead.

## 10. Reference repositories

The earlier repositories are read and copied from. They are never built
against. `tools/fetch-refs.sh` clones them next to this repository, in
`../imce-refs/`, at the commits pinned in `docs/references.lock`.

- Copy from a reference only where the port map (package S6) says `port`.
- Copy from MdeCpp only at or after the commit that ADR 0004 records.
- Every copy adds an entry to `NOTICE` and keeps the original copyright line.
- Nothing in `../imce-refs/` is edited, built into IMCE, or added to a build
  file.

## 11. Tools

| Tool | Use |
|---|---|
| `tools/task.sh` | Runs the current unit commands; `status` shows progress. See `docs/GETTING_STARTED.md`. |
| `tools/check_tasks.py` | Validates unit files, the index and the instruction files; `--write-index` regenerates the index |
| `tools/check_scope.py <ID>` | Checks that the change stays inside the unit's `paths` |
| `tools/isolated.sh` | Inactive launcher prototype. Its separate verification requires the live T10/T11 suite on an independently approved worker. |
| `.claude/skills/` | `/unit-implement <ID>`, `/unit-record <ID>`, `/unit-status` and `/autopilot` inside a Claude Code session |
| `.claude/settings.json` | The model and the permission rules. Units run in auto mode, without questions. `git merge`, `gh pr merge`, `git tag`, `git rebase`, force pushes and a bare `git commit` are denied. |

An assistant does not edit `.claude/settings.json`, the workflows in
`.github/` or the files in `tools/` unless its unit lists them in `paths`.

## 12. Autonomous runs

ADR 0008 governs the current runner. ADR 0010 sets its rollout conditions. The lead starts one with
`tools/task.sh autopilot` or `/autopilot`; the prompt is the skill file
`.claude/skills/autopilot/SKILL.md`.

**Paused.** No unattended autopilot run starts until S4.1 has brought
the autopilot and unit-record skills to the seven steps of PLAN 9.1 and
the lead has accepted a watched run (PLAN 9.2). That watched run is the
replacement T9′ of S4.2, once the lead has approved it; S4.2 is recorded
only with its evidence (`docs/tasks/README.md`, Order of work).

Until S4.3 and S4.4 are both verified (ADR 0010), the lead supervises
publication, checks each review and CI revision, and arranges the
independent review of substantive corrections. The current review command is read-only.
After rollout the runner must preserve PLAN 9.1 ownership, publish a
separate record PR and enforce the two-round repair limit of ADR 0008.

A unit that is unclear, needs a decision, or still fails after two rounds
is left for the lead with the reason, as a draft pull request or in the
run's report. The autopilot does not improvise around it.

## 13. Workspaces

Tasks are separated by branches, not by folders. Normally there are two
working trees of one clone:

```text
<parent folder>/
├── imce/          the lead's main checkout; stays on main and clean
├── imce-dev/      the shared development workspace of Claude and Codex
└── imce-reports/  review and session reports (not a working tree)
```

- `imce-dev` is reused for every unit: switch to the unit's branch
  there. Do not create a folder per unit or per review.
- Claude and Codex use `imce-dev` one after the other, never at the same
  time. A reviewer reads the committed head; it needs no folder of its
  own.
- Before switching branches, starting a unit or removing a working
  tree, run `tools/task.sh workspace [DIR]`. It refuses (exit 1) if the
  tree has uncommitted or untracked changes, if its branch has commits
  that are not pushed, or if a detached HEAD is on no remote branch.
  `start` runs the same check before it leaves a branch. `record` runs it
  at every entry, also when it is already on the record branch, and
  again after creating or switching to that branch, before it starts an
  assistant: a dirty or unpublished record branch is committed with
  `tools/task.sh commit <ID>` and pushed first. Then
  confirm that the previous unit's handoff (pushed head, saved report)
  is done, that no other assistant is working in the folder, and that
  the target branch and its SHA are the ones intended. If any check
  fails, stop and report why.
- For S4.2 T9′, after the safe-switch check, fetch main and use
  `git switch --detach <authorised-full-main-SHA>` in `imce-dev`. The
  lead invokes `autopilot --watched UNIT FULL_MAIN_SHA` through the
  approved dispatcher. It rechecks the clean checkout and fetched main.
- A temporary extra working tree is allowed only for genuinely parallel
  units or for recovery. Remove it with `git worktree remove <path>`
  (never `--force`) once `tools/task.sh workspace <path>` passes.
- Never use `git reset --hard`, `git clean -fd`, `git worktree remove
  --force`, `IMCE_FORCE` or a force push to tidy a workspace.
- A record is made in `imce-dev` on the branch `<id>-record` from the
  fetched `origin/main` (`tools/task.sh record <ID>`), and published as
  its own pull request (ADR 0010). Nothing is committed on `main`.
