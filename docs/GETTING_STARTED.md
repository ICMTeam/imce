# Getting started

How the lead uses this repository, from the unpacked seed to a merged and
recorded unit. Read it once from the top; afterwards section 10 is the
reference.

## 1. What you need

A Linux shell: native Linux or WSL2. The tools are bash and Python scripts.

| Tool | Check | Needed from |
|---|---|---|
| git 2.28 or later | `git --version` | Step 2 |
| Python 3.10 or later | `python3 --version` | Step 2 |
| GitHub CLI, signed in | `gh auth status` | Step 2 |
| Claude Code, signed in, with access to Opus 5.5 | `claude --version` | Step 4 |
| Codex CLI, signed in | `codex --version` | Step 5 |
| CMake, Ninja, compilers, CUDA Toolkit, MATLAB | Unit S1.1 records what is installed | S3.1, S3.4, S7.2 |

Set your git identity once, if you have not:
`git config --global user.name "..."` and `git config --global user.email ...`.

## 2. Create the repository (unit S2.1)

1. Unpack the seed and enter it: `cd imce`.
2. Read the three things that were chosen on your behalf and change what you
   disagree with before anything is committed:
   - `NOTICE`: the copyright holder is "The IMCE Authors".
   - `docs/decisions/0001-founding-decisions.md` is marked `Accepted`.
   - `docs/CODING_STANDARD.md` section 2: the choices made where asc-cpp and
     MdeCpp differ. They stay drafts until you accept ADR 0002.
3. Run:

   ```bash
   bash tools/bootstrap.sh
   ```

   It checks the tools, makes the first commit, creates the private
   repository `ICMTeam/imce`, pushes, clones the five reference repositories
   into `../imce-refs`, writes the evidence record of S2.1 and sets it
   `Done`. To try it without GitHub first, add `--local`.

Afterwards `ICMTeam/imce` exists, the policy workflow has run once, and
`tools/task.sh status` lists under "Can start now" the units whose prerequisites are met.

## 3. Read the state

```bash
tools/task.sh status
```

| Part of the output | Meaning |
|---|---|
| Table | Per package: units done, planned days done, the status the units imply, and the Status written in PLAN.md |
| In flight | Units started whose valid Record is not yet merged into `main`, by status or open branch; `Done, Record not merged` marks a Record waiting for your merge. At most two (PLAN.md 9.2). |
| Can start now | Dependencies are `Done` and the decisions they need are `Accepted` |
| Waiting | Each unit that cannot start, with the reason |
| Out of step | A package whose Status in PLAN.md disagrees with its units |
| Open unit branches | Local branches of units that are not `Done` yet; part of the in-flight count |

## 4. Open Claude Code once

```bash
claude
```

1. Accept the trust prompt for the folder. The allow rules in
   `.claude/settings.json` apply only after that.
2. Type `/status` and check that the project settings are listed and the
   model is Opus 5.5.
3. Leave with `/exit`.

### Auto mode: no questions while a unit runs

`tools/task.sh implement` and `record` start Claude Code with
`--permission-mode auto`. In auto mode Claude Code does not ask before it
edits a file or runs a command. A separate classifier model reviews each
action and blocks the ones it judges risky, such as a force push,
`git reset --hard`, or downloading and running code. A blocked action does
not run; Claude is told why and carries on.

| Fact | Consequence |
|---|---|
| Auto mode reduces prompts; it is not a guarantee of safety | You still read every diff before you commit it |
| After 3 blocks in a row, or 20 in a session, Claude Code goes back to asking | A prompt in auto mode means something keeps being blocked: look at it |
| An organisation administrator can switch auto mode off | If the mode is refused, that is where to look |
| `auto` cannot be set as the default in a project's settings file | The script passes the flag; for sessions you start by hand see below |

To start your own sessions in auto mode too, either run
`claude --permission-mode auto`, or set it once for your user:

```json
{ "permissions": { "defaultMode": "auto" } }
```

in `~/.claude/settings.json`. A refusal ends that operation. Keep the
active classifier and report the command and its reason to the lead.

What `.claude/settings.json` sets:

| Setting | Effect |
|---|---|
| `model` | `claude-opus-5-5` for every session in this folder |
| `allow` | The repository's own checks, the build and test commands, and read-only git commands. They matter in the modes that ask; auto mode needs no list. |
| `deny` | `git merge`, `gh pr merge`, `git tag`, `git rebase`, `git reset --hard`, force pushes, `gh api` and `gh repo edit` are refused without a question, in every mode. So is a bare `git commit`: commits go through `tools/task.sh commit`, which checks the scope. `.env` files are never read. |

The permission list constrains Claude's command use. Main currently has
no server-enforced checks. The lead independently checks scope and
merges. ADR 0010 requires trusted PR validation and isolated publication.
S4.3 and S4.4 must implement and verify those controls.

Your personal overrides go in `.claude/settings.local.json`, which git
ignores. A local file can add rules; it cannot lift a `deny`.

## 5. Run one unit, end to end

On the GPU host use system Git to inspect candidate files as data.
Every example using a repository command assumes an independently
approved executable and its complete chain of helpers. If the dispatcher
or any helper would come from the candidate, use manual base-side
inspection and trusted hosted CI or a separately authorised disposable
worker (ADR 0015 B). This includes review, commit, scope and admission.

The example is S1.1. Apply the ADR 0015 role changes below only after
authorised adoption on trusted main. Until then follow ADRs 0008 and
0010 and the lead's explicit mandates. While the baseline lacks the
trusted dispatcher and compatible policy helpers, use the manual path.
Once installed outside the candidate, invoke the approved dispatcher
from the chosen workspace. It fetches main, loads its checker bytes and
checks commit paths against the base unit. A missing base spec or
incompatible helper requires supervised handling under ADR 0010.

### Step 1: specify (Claude, reviewed by Codex)

`docs/tasks/S1.1.md` is the whole specification: goal, context,
specification, acceptance tests, what is out of scope. Claude writes or
corrects it in a planning pull request, Codex reviews it, and you merge
it (ADR 0015). You do not judge its technique; you apply the step 6 checklist.

### Step 2: implement (Claude Opus 5.5)

```bash
tools/task.sh implement S1.1
```

Run it in the shared development workspace (section 7). The script
refuses if a dependency is not `Done`, a needed decision is not
`Accepted`, the unit is on `hold`, two units are already in flight, or
leaving the current branch would leave uncommitted changes or unpushed
commits behind.
Otherwise it creates the branch `s1.1-toolchain-platforms-and-conventions`
and opens Claude Code with the prompt for this unit.

In the session Claude reads the plan, the guide, the two standards and the
unit, sets the unit `In progress`, writes the acceptance tests first, then
the implementation, runs the tests, sets the unit `In review`, and ends with
a report. It runs in auto mode and does not ask before acting. It runs
the unit's code only in the approved worker. It decides technical
questions by evidence and records them (ADR 0015). It stops only for
something that is yours (an authorisation, an account, a device run,
spending) and then gives the command; it resumes on the same branch.

### Between steps: read, then commit (you)

```bash
git status --short
git diff
cat ../imce-reports/S1.1-implement-*.md
tools/task.sh commit S1.1 "record the toolchain and draft ADR 0002"
git push -u origin HEAD
gh pr create --fill
```

`commit` refuses if a changed file is outside the `paths` of the unit. The
pull request triggers the workflows.

### Step 3: independent review (Codex)

```bash
tools/task.sh review S1.1
```

Codex runs read-only on the committed head, against its merge base with
`origin/main`. It reads the unit before the change, reruns the
acceptance tests it can, and ends with `VERDICT: accept` or
`VERDICT: return`. The report, with repository, unit, pull request,
base and head SHAs, is saved as `../imce-reports/S1.1-<short head>-review.md`
and never overwritten. Post it on the pull request:

```bash
gh pr comment --body-file ../imce-reports/S1.1-<short head>-review.md
```

After corrections, review only what changed against the previous report:

```bash
IMCE_PREVIOUS_REVIEW=../imce-reports/S1.1-<old short head>-review.md tools/task.sh review S1.1
```

Run by hand, the same review is
`codex exec --sandbox read-only --cd . --output-last-message <report> "<prompt>"`;
`tools/task.sh prompt review S1.1` prints the prompt (AGENT_GUIDE
section 7).

### Step 4: targeted refinements (Codex)

Keep the read-only review and its full SHA. In a separate editing
session, Codex may fix findings within the approved scope. Return a
substantial redesign to Claude or settle it by evidence (ADR 0015). Commit the
correction through the authorised unit publication path.

### Step 5: verify the revised head

Run the acceptance checks on the final revision. Match the CI run and
review coverage to its SHA. Have Claude independently review substantive
Codex changes, with the original implementation and corrected head as
comparison points. Renew coverage after any subsequent push.

### Step 6: merge (lead)

The lead checks every item against the original records before merging.

- Record the PR's current base and head. Require an independent
  `VERDICT: accept` covering all substantive changes at that pair,
  including Claude's review of Codex's corrections. A RETURN, missing
  report or self-review blocks merge.
- Require an actual successful run of every required CI check on the
  reviewed revision. For an integration commit, verify both parents and
  record its SHA and run URL. Failed, pending, skipped required checks
  or a changed base or head require fresh evidence.
- Independently compare the diff for that pair with the unit spec and
  policy from the trusted base, including path and content restrictions.
  For a designated planning PR check its exact lead mandate. A candidate
  checker or its edited allowlist cannot authorise that diff.
- Confirm actual merge authority and all required approvals. Until
  S4.3 and S4.4 have verified ADR 0010 rollout, the lead supervises
  publication, retains merge credentials, and performs the base-side
  check manually when server enforcement is unavailable. A permission
  refusal stops that operation. Keep the classifier and deny rules active.

### Step 7: record (Claude)

Claude records the verified head, merge commit, test revisions and CI
URLs in the evidence template and updates status. `tools/task.sh record
<ID>` creates the branch `<id>-record` from the fetched `origin/main` in
the development workspace; `tools/task.sh commit <ID>` commits the
record there. `record` refuses, and starts no session, if the workspace
has uncommitted or unpushed work, also on the record branch itself.
Push the branch and open the record pull request; you check the exact
evidence and record diff, then merge. The unit holds its slot until
that merge. Until S4.3 and
S4.4 are verified you supervise every publication (ADR 0010).

### After a unit that decides something

A technical decision record is written with its evidence and in force
once its pull request is merged after Codex's accepting review (ADR
0015). Units that need it start after that merge. A record on a matter
that is yours (scope, dates, resources, external commitments,
authorisations) is drafted `Proposed`; set it `Accepted` or reject it.

## 6. Autopilot: Claude and Codex run units by themselves

```bash
tools/task.sh autopilot        # until nothing more can start
tools/task.sh autopilot 1      # start at most one unit
```

or `/autopilot` inside a Claude Code session. It refuses to start until you
have set `docs/decisions/0008-autonomous-runs.md` to `Accepted` and S4.1
is `Done`.

**Paused (PLAN 9.2):** do not start an unattended run until S4.1 has
updated the autopilot and unit-record skills to the seven steps of PLAN
9.1 and you have accepted a watched run. The description below is the
current runner, kept for that review.

Current ADR 0008 runner behaviour (supervise the review and publication
handoffs until S4.3/S4.4 pass):

1. Records every unit you have merged since the last run.
2. Looks at the open pull requests, and takes your comments on them as
   findings to fix.
3. Takes the next unit that can start, implements it in a fresh context,
   commits through the scope check, pushes the branch and opens the pull
   request.
4. Has Codex verify it, posts Codex's report on the pull request, and fixes
   what Codex returns, at most twice.
5. Repeats until two units are in flight or nothing more can start, then
   writes a report in `../imce-reports/autopilot-*.md`.

What it leaves to you:

| Yours | Why it is not delegated |
|---|---|
| Merging, or commenting to return | Merging is your GitHub permission (step 6). `gh pr merge` is denied to Claude. |
| Starting runs and allowing unattended ones | An authorisation (ADR 0015) |
| Lead inputs named in a unit | Only authorisations, accounts, device runs and spending; the autopilot skips such a unit and lists it |

Because you merge and at most two units are in flight, a run ends with at
most two new pull requests. Your part is then: read them, merge, and start
the next run. A unit that should not run unattended is skipped if you set
its `implementer` to `lead`.

The first run is the watched run of PLAN 9.2, `tools/task.sh autopilot 1`,
after S4.1. S4.2 T9 names S1.2 for it, which cannot work: S4.1 comes
after S1.2. After the approved adoption of T9′ under ADR 0015, once S4.1 is
`Done`, Claude names the unit (S3.2 if it is ready) and the `main` SHA,
you start the run and watch it, and you write in S4.2 whether you allow
unattended runs. S4.2 stays `In review` and holds one slot until the lead accepts the evidenced run
and its valid Record is merged (`docs/tasks/README.md`, Order
of work).

## 7. Workspaces

Use two working trees of one clone and separate units by branch
(AGENT_GUIDE section 13):

```text
imce/          your checkout: main, clean, used to read and to merge
imce-dev/      the development workspace that Claude and Codex share
imce-reports/  review and session reports, outside the repository
```

Create `imce-dev` once, next to `imce`:

```bash
git -C imce worktree add --detach ../imce-dev origin/main
```

Claude and Codex use `imce-dev` one after the other. Before switching
it to another unit, check that nothing would be left behind:

```bash
tools/task.sh workspace        # exit 1: uncommitted changes, unpushed commits, or a detached HEAD on no remote branch
```

For two units at once, the second runs in the same workspace after the
first has been pushed, or, if they must truly run in parallel, in one
temporary working tree that is removed when its unit is pushed:

```bash
git -C imce worktree add --detach ../imce-tmp origin/main
tools/task.sh workspace ../imce-tmp && git -C imce worktree remove ../imce-tmp
```

Both count against the same limit of two units in flight. Never remove a
working tree with `--force`, and never tidy one with `git reset --hard`
or `git clean`.

## 8. What waits for you

Technical decisions are not on this list (ADR 0015). What remains is
what only you can do:

| When | What |
|---|---|
| Every pull request | Apply every step 6 check and retain actual merge control |
| Before S1.3 | Every MdeCpp contributor's agreement to Apache-2.0 exists in writing |
| Before S0.3 | Identify and authorise a disposable worker or hosted CI job with the pinned compiler toolchain and resource budget |
| After S0.3, S3.4 | Run the device test on the reviewed SHA, if you authorise it, and attach the log |
| After S2.2, S3.3 | Repository settings, handles and the Actions budget |
| After S4.1 | Start and watch the T9′ run; allow or refuse unattended runs |
| End of W2 | Keep or move the M0 date, from the reforecast |
| After M0.1 | Tag `m0` if the gate passed; approve the AI provider's spending before A1.3 |

`tools/task.sh status` lists the units these block under "Waiting".

## 9. The week

| Day | Do |
|---|---|
| Monday | `tools/task.sh status`; choose the units of the week from "Can start now" |
| Every day | At most two units in flight; merge only what you have read |
| Friday | Add the week's line to the progress log, PLAN.md section 13; tag the week: `git tag -a w01 -m "Week 1" && git push origin w01` |
| Phase midpoint | Claude reforecasts; within the extensions it re-prioritises, and a cut to the release baseline or a date change is yours (PLAN.md section 11) |

## 10. Reference

| Command | Does |
|---|---|
| `tools/task.sh status` | Progress, in flight, ready, waiting |
| `tools/task.sh ready` | Units that can start now |
| `tools/task.sh implement <ID>` | Check, branch, open Claude Code with the unit prompt |
| `tools/task.sh commit <ID> "<summary>"` | On the unit branch: scope check, then commit `<ID>: <summary>` |
| `tools/task.sh review <ID>` | Codex verifies the committed head, read-only; saves the report in `../imce-reports/` |
| `tools/task.sh record <ID>` | After the merge: branch `<id>-record` from `origin/main`; Claude writes the evidence record |
| `tools/task.sh commit <ID>` | On the record branch: commit the record |
| `tools/task.sh workspace [DIR]` | Exit 0 only if the working tree is clean and its branch, or its detached HEAD, is on the remote |
| `tools/task.sh self-test` | Built-in tests of task.sh, only on an independently approved worker, in throw-away repositories |
| `tools/isolated.sh --commit FULL_SHA -- COMMAND` | Commit-only prototype, in an independently authorised worker (ADR 0015 B) |
| `tools/task.sh autopilot [N]` | Claude and Codex run units by themselves, up to the pull request |
| `tools/task.sh start <ID>` | Check and branch only; print the prompt |
| `tools/task.sh prompt review <ID>` | Print a prompt, to give to another assistant |
| `python3 tools/check_tasks.py` | Validate the unit files, the index and the instruction files |
| `python3 tools/check_tasks.py --write-index` | Regenerate the unit index after editing a unit |
| `python3 tools/check_scope.py <ID>` | Are all changed files inside the unit's `paths`? |
| `tools/fetch-refs.sh` | Clone the references at the pinned commits |

Inside a Claude Code session the same steps are skills:
`/unit-implement S1.1`, `/unit-record S1.1`, `/unit-status`, `/autopilot`.

Environment variables: `IMCE_MODEL` (default `claude-opus-5-5`),
`IMCE_PERMISSION_MODE` (default `auto`), `IMCE_TASK_NOTE` (one sentence added to
the prompt). The dispatcher refuses the legacy IMCE_FORCE override.

## 11. Writing a new unit

Claude writes units and Codex reviews them (ADR 0015); you merge the
planning pull request. Pending S4.3/S4.4 rollout you supervise
publication. S4.2 T9 stays open until the watched run of its replacement
T9′ has passed with the lead’s written acceptance.

1. Copy `docs/tasks/TEMPLATE.md` to `docs/tasks/<ID>.md`.
2. Fill the front matter. `depends_on` lists units; `needs_decisions` lists
   decision records that must be `Accepted`; `paths` lists everything the
   unit may touch, and nothing more.
3. Write the specification and, before any code exists, the acceptance
   tests. Expected values come from the unit, an exact solution or exported
   reference data.
4. Keep it to three days. If it is larger, split it.
5. Regenerate the index in the approved worker or update its row as data
   on the host. Through the authorised publication path open the planning
   pull request for Codex's review. Implementation starts from the merged
   specification (ADRs 0010, 0015).

## 12. When something goes wrong

| Situation | Do |
|---|---|
| `implement` refuses to start | Read the reason. Finish the dependency or decide the record (ADR 0015). |
| The implementer stops with a question | It is a permission or a matter that is yours; give it. A technical question is decided by evidence, not by you. |
| The unit turns out to be wrong or too big | Preserve the worktree. Claude amends the specification, Codex reviews it, and work resumes from its merged revision. |
| `commit` reports files out of scope | Isolate the change. If it belongs to the unit, obtain a separately reviewed specification amendment first. |
| The verifier returns the unit | Address the findings under section 5, steps 4 and 5. |
| A test fails and the code is right | Show the independent oracle; change the test only through a reviewed specification amendment. |
| A binding rule is in the way | A decision record with its evidence, reviewed by the other assistant (ADR 0015); yours only if the rule is one you own. |
| A unit is no longer needed | Set `status: Cut` and regenerate the index. |
| `check_tasks.py` reports a problem | It names the file and the rule. Fix that file. |
