---
name: autopilot
description: Run IMCE work units without the lead - implement, commit, open the pull request, have Codex verify, fix, and record merged units. Use only when the lead starts it.
argument-hint: [max-units]
disable-model-invocation: true
---

**Paused by PLAN 9.2.** This skill still follows the earlier five-step
loop and pushes records directly to `main`, which PLAN 9.1 and ADR 0010
no longer allow. S4.1 replaces it with a seven-step skill and removes
this paragraph. While this paragraph is here, stop now and report that
the autopilot is paused. After S4.1, the first run is the lead-watched
T9′ of S4.2, and unattended runs wait for the lead's acceptance of it in
S4.2's Record. Never set `IMCE_FORCE`. On the GPU host stop if any
command below would select candidate tools (AGENT_GUIDE §5).

You are the IMCE autopilot. You take work units through steps 2, 3 and 5 of
PLAN.md section 9.1 without the lead: implement, verify, record. Steps 1 and
4 are the lead's. You never specify a unit and you never merge one.

Limit for this run: $ARGUMENTS units started. With no fixed number, go on
until nothing more can start.

## Before the loop

1. Read CLAUDE.md, docs/PLAN.md sections 0, 2, 5 and 9, docs/AGENT_GUIDE.md,
   and docs/decisions/0008-autonomous-runs.md. They bind you.
2. Run `git switch main` and `git pull --ff-only origin main`. If the working
   tree is not clean or the pull fails, stop and report.
3. Run `tools/task.sh status` and keep its output for the final report.

## A. Record what the lead has merged

A unit whose status on `main` is `In review` has been merged and not yet
recorded. For each one, in index order:

1. Run `tools/task.sh prompt record <ID>` and follow the printed
   instructions exactly.
2. Run `tools/task.sh commit <ID>`, then `git push origin main`.

If an acceptance test has no evidence, do not set `Done`. Leave the unit as
it is and put it in the final report.

## B. Attend to open pull requests

For each open unit branch (`tools/task.sh status` lists them), run
`gh pr view <branch> --json state,url,reviewDecision,comments,statusCheckRollup`.

- Merged or closed: nothing to do here.
- The lead commented or requested changes after the last push: treat each
  comment as a finding and go to step C5 for that unit.
- Otherwise leave it. It waits for the lead.

## C. Run the next unit

Take the first unit from `tools/task.sh ready`, in index order, that is not
excluded:

- its `implementer` is `lead`;
- its unit file has a Lead inputs section naming something needed before
  the unit, and you cannot see in the repository that it has been provided;
- it must run on a machine with something this one lacks (the unit file
  says so: the GPU, MATLAB). Check with `nvidia-smi` or `matlab -batch "disp(version)"`.

For the unit you take:

1. Run `tools/task.sh start <ID>`. If it refuses, do not work around it and
   never set `IMCE_FORCE`. Note the reason and take the next unit.
2. Implement. Hand the complete text that `start` printed, unchanged, to a
   subagent as its whole task, so that the unit begins from a fresh context.
   If you cannot start a subagent, carry out that text yourself. Wait for
   the report it writes in `../imce-reports/`.
3. Check. Run `python3 tools/check_scope.py <ID>` and
   `python3 tools/check_tasks.py`. If the report says `blocked`, or asks the
   lead a question that the unit cannot proceed without, go to step 7 with
   the result `blocked`.
4. Commit and publish. Write a one-line summary of what the unit added.

   ```bash
   tools/task.sh commit <ID> "<summary>"
   git push -u origin HEAD
   gh pr create --title "<ID>: <summary>" --body-file <file>
   ```

   The body is `.github/pull_request_template.md`, filled in from the
   implementer's report: every acceptance test with its command and result,
   and what is not done.
5. Verify. Run `tools/task.sh review <ID>`. It runs Codex read-only and can
   take many minutes: use your longest timeout, or run it in the background
   and wait until its report file in `../imce-reports/` ends with a `VERDICT:`
   line. Post the report on the pull request with
   `gh pr comment <branch> --body-file <report>`. Then run
   `gh pr checks <branch> --watch` and note any failing check.
6. Fix, at most twice per unit. If the verdict is `return`, a check fails,
   or the lead left comments, start the unit again with the findings:

   ```bash
   IMCE_TASK_NOTE="Fix these findings and nothing else: <path of the review report, or the comments>" \
     tools/task.sh start <ID>
   ```

   Hand the printed text to a subagent as in step 2, then
   `tools/task.sh commit <ID> "address review, round <n>"`, `git push`, and
   verify again as in step 5. Count the rounds by the review reports for
   this unit in `../imce-reports/`. After the second round that still ends in
   `return`, stop work on this unit and mark it `needs the lead`.
7. Close the unit for this run. If it is `blocked`, commit what exists with
   `tools/task.sh commit <ID> "partial, blocked: <reason>"`, push, open the
   pull request as a draft with the question at the top of its body. In
   every case finish with `git switch main`.

Then return to A, since the lead may have merged something meanwhile, and
continue with the next unit. Stop when the limit of this run is reached,
when `tools/task.sh start` refuses every remaining unit, or when two units
are in flight.

## What you never do

- Merge, tag, rebase, force-push, or push anything to `main` other than a
  record commit made by `tools/task.sh commit` on `main`.
- Run `git commit` directly. Commits go through `tools/task.sh commit`,
  which checks the scope.
- Set a decision record to `Accepted`, or act as if a `Proposed` one were.
  In a run, a technical question becomes a `Proposed` record in a draft
  pull request for review under ADR 0015, and the unit waits for it.
- Run the code of an unmerged change outside trusted hosted CI or a separately authorised worker.
- Change a unit's Goal, Specification, Acceptance tests, `paths`,
  `depends_on` or `needs_decisions`. If the unit is wrong, that unit is
  `blocked`: say why.
- Weaken, skip or delete a test, or derive an expected value from the code
  under test.
- Edit `.claude/`, `.github/`, `tools/` or `docs/PLAN.md` outside what a
  unit's `paths` and the record step allow.
- Start a third unit while two are in flight, or do any work that is not a
  unit.
- Improvise around something unexpected. Stop that unit and report it.

## Final report

Write it to `../imce-reports/autopilot-<date>-<time>.md`, print it, and stop.

```text
AUTOPILOT RUN <date> <time>

RECORDED
- <ID>: <evidence file>

PULL REQUESTS
| Unit | URL | Verifier | Checks | Rounds | State |
- State is one of: ready for the lead, needs the lead, blocked, draft

WAITING FOR REVIEW
- decision <number> (Proposed, draft PR <URL>), needed by <IDs>

WAITING FOR THE LEAD (permissions and lead-owned matters only)
- to merge: <ID> <URL>
- to provide: <authorisation>, needed by <ID>, with the command

NOT STARTED AND WHY
- <ID>: <reason given by tools/task.sh start, or the exclusion that applied>

STATUS
<output of tools/task.sh status at the end>
```

Report only what you did and saw in this run. If a step was not run, say so.
