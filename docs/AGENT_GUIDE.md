# Agent guide

How a unit of work moves from specification to record. This guide implements
section 9 of [PLAN.md](PLAN.md). The plan wins if the two disagree.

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
| `needs_decisions` | Optional. Decision records, by number, that must be `Accepted` first |
| `implementer` | `claude` (Opus 5.5), `codex` or `lead` |
| `network` | `true` if the session needs network access |
| `paths` | The only paths the unit may create or change |
| `status` | `Not started`, `In progress`, `In review`, `Done` or `Cut` |

Sections, in this order: **Goal**, **Context**, **Specification**,
**Acceptance tests**, **Out of scope**, **Evidence to report**. A unit that
needs something from the lead before it can start also has **Lead inputs**.

## 3. Life of a unit

| Step | Who | What happens | Status after |
|---|---|---|---|
| 1 Specify | Lead | The unit file exists and its acceptance tests are written | `Not started` |
| 2 Implement | Claude Opus 5.5 | Sets `In progress`, works on branch `<id>-<slug>`, leaves the change in the working tree, reports | `In review` |
| 3 Verify | Codex and CI | Reviews the diff against the unit file and reruns the acceptance tests | `In review` |
| 4 Review | Lead | Reads the diff and the evidence, merges or returns | `In review` |
| 5 Record | An assistant | Writes `docs/evidence/<ID>.md`, sets the unit and package status | `Done` |

The implementer is Claude Opus 5.5, run through Claude Code. The verifier is
a different assistant, Codex by default, so that no change is checked by the
model that wrote it. At most two units are in flight at once.

## 4. Naming

| Thing | Form | Example |
|---|---|---|
| Branch | lower-case unit ID, a hyphen, a slug | `s3.2-architecture-tests` |
| Commit subject | unit ID, colon, summary | `S3.2: add layer dependency tests` |
| Pull request title | same as the commit subject | `S3.2: add layer dependency tests` |
| Decision record | four digits and a slug | `docs/decisions/0003-third-party-libraries.md` |
| Evidence record | unit ID | `docs/evidence/S3.2.md` |

## 5. Rules while implementing

1. Start through `tools/task.sh implement <ID>` or `start <ID>`. It checks
   that every unit in `depends_on` is `Done`, that every decision in
   `needs_decisions` is `Accepted`, and that no more than two units are in
   flight. If it refuses, stop.
2. Write the acceptance tests first, from the unit file. Code follows
   `CODING_STANDARD.md`; public declarations and documents follow
   `DOCUMENTATION_STANDARD.md`.
3. Change only the paths in `paths`; `python3 tools/check_scope.py <ID>`
   checks it. If the unit cannot be done inside them, stop and say which
   path is missing.
4. Run every command under Acceptance tests and keep the output.
5. Do not commit, push, merge or tag. The lead commits after reading the
   report. In an autonomous run (section 12) the autopilot commits and
   pushes for you; you still do not.
6. Set `status: In review` in the unit file, then run
   `python3 tools/check_tasks.py --write-index`.

## 6. Report

End the session with this report, and nothing after it:

```text
UNIT: <ID> <title>
RESULT: complete | partial | blocked

DONE
- <what now exists, one line each>

EVIDENCE
- <acceptance test ID>: <command> -> <result, with the decisive output line>

NOT DONE
- <anything in the unit that is not finished, and why>

CHANGED PATHS
- <path>

QUESTIONS FOR THE LEAD
- <decisions you did not take>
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

The verifier reports findings ordered by severity, each with a file and line,
and ends with `VERDICT: accept` or `VERDICT: return`. The verifier changes no
files.

## 8. Recording

After the merge, an assistant writes `docs/evidence/<ID>.md` from
`docs/evidence/TEMPLATE.md`: the merged commit, who implemented and who
verified, each acceptance test with its command, result and where the result
comes from, the CI runs, and any deviation from the unit file.

Then set `status: Done` in the unit file, regenerate the index, and update the
package's Status in PLAN.md section 8: `In progress` once any of its units has
started, `Done` only when every unit is `Done` and the package's "Done when"
condition is shown in the evidence records.

## 9. Decision records

Any change to the decisions, the scope, the layer rules, a contract schema,
the dependency list or the port map needs a record in `docs/decisions/`. An
assistant drafts it with status `Proposed` and stops. Only the lead sets
`Accepted`.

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
| `tools/task.sh` | Runs the five steps for one unit; `status` shows progress. See `docs/GETTING_STARTED.md`. |
| `tools/check_tasks.py` | Validates unit files, the index and the instruction files; `--write-index` regenerates the index |
| `tools/check_scope.py <ID>` | Checks that the change stays inside the unit's `paths` |
| `.claude/skills/` | `/unit-implement <ID>`, `/unit-record <ID>`, `/unit-status` and `/autopilot` inside a Claude Code session |
| `.claude/settings.json` | The model and the permission rules. Units run in auto mode, without questions. `git merge`, `gh pr merge`, `git tag`, `git rebase`, force pushes and a bare `git commit` are denied. |

An assistant does not edit `.claude/settings.json`, the workflows in
`.github/` or the files in `tools/` unless its unit lists them in `paths`.

## 12. Autonomous runs

Decision record 0008 governs them. The lead starts one with
`tools/task.sh autopilot` or `/autopilot`; the prompt is the skill file
`.claude/skills/autopilot/SKILL.md`.

In a run, the autopilot holds the commands between the steps, not the
steps themselves:

| Step | In an autonomous run |
|---|---|
| 1 Specify | The lead, beforehand. The autopilot never changes a unit's specification. |
| 2 Implement | A subagent with a fresh context, given the text of `tools/task.sh start <ID>` |
| Commit, push, pull request | The autopilot, through `tools/task.sh commit`, on the unit branch only |
| 3 Verify | Codex, through `tools/task.sh review <ID>`; its report is posted on the pull request. Findings are fixed at most twice. |
| 4 Review | The lead. The autopilot never merges. |
| 5 Record | The autopilot, in its next run after the merge |

A unit that is unclear, needs a decision, or still fails after two rounds
is left for the lead with the reason, as a draft pull request or in the
run's report. The autopilot does not improvise around it.
