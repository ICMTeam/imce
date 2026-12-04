# Commands

What is particular to each Phase 0 unit: where it runs, what the lead does
before and after, and the commands that differ from the standard loop.
[GETTING_STARTED.md](../GETTING_STARTED.md) explains the loop itself.

Claude Opus 5.5, through Claude Code, implements. Codex verifies, so that no
change is checked by the model that wrote it.

## The standard loop

```bash
tools/task.sh status                      # what can start, what waits and why

tools/task.sh implement S3.2              # check, branch, Claude Opus 5.5 implements
git diff                                  # read the change and the report in .imce/reports/
tools/task.sh commit S3.2 "add architecture tests"
git push -u origin HEAD && gh pr create --fill

tools/task.sh review S3.2                 # Codex verifies, read-only
gh pr merge --squash --delete-branch      # after your own review

git switch main && git pull
tools/task.sh record S3.2                 # Claude writes the evidence record
tools/task.sh commit S3.2 && git push     # on main this commits "S3.2: record"
```

Unless a section below says otherwise, a unit is exactly this loop with its
own ID. `implement` and `record` run Claude Code in auto mode, so they do
not stop to ask; add `-p` after the unit ID to run one without a terminal.

## Unattended

```bash
tools/task.sh autopilot        # or: tools/task.sh autopilot 1
```

After decision record 0008 is `Accepted`, this runs the loop above by
itself up to the pull request, has Codex verify, and records what you have
merged. Merging stays yours. See GETTING_STARTED.md, section 6.

## S0.1 planning mandate

The lead authorised a planning branch, commit and PR from the approved
base. The ordinary start command requires an existing unit file and
cannot introduce S0.1. Review its explicit file list and both Proposed
ADRs as a planning change. The lead decides and merges.

## Week 1

### S2.1 Create the repository (lead)

```bash
cd imce                                   # the unpacked seed
bash tools/bootstrap.sh                   # add --local to try it without GitHub
```

### S1.1 Toolchain, platforms and conventions

Run on the computer with the RTX 3060. Afterwards decide each row of
`docs/decisions/0002-*.md`, bring the two standards in line, set the record
`Accepted`, and commit on `main`:

```bash
git commit -am "S1.1: accept ADR 0002" && git push
```

### S1.2 Third-party libraries

Afterwards edit `docs/decisions/0003-*.md` and `docs/dependencies.json`, set
the record `Accepted`, and commit as `S1.2: accept ADR 0003`.

### S1.3 MdeCpp licence and provenance

Before it: every MdeCpp contributor's agreement to Apache-2.0 exists in
writing. Part A runs in your working copy of MdeCpp, not in `imce`:

```bash
cd ../MdeCpp
git switch -c relicense-apache-2.0
claude --model claude-opus-5-5 \
  "Read ../imce/CLAUDE.md and ../imce/docs/tasks/S1.3.md. Carry out Part A of unit S1.3 in this repository, MdeCpp: steps 1 to 5 and nothing else. Do not commit. End with the results of acceptance tests T1 to T4."
```

Fill the two empty columns of `docs/relicensing.md`, commit, merge to
MdeCpp's main branch, and push. Then Part B, in `imce`, with the standard
loop and a note:

```bash
cd ../imce
IMCE_TASK_NOTE="Part A is merged in MdeCpp at commit <full hash>. Do Part B only." \
  tools/task.sh implement S1.3
```

Afterwards set `docs/decisions/0004-*.md` to `Accepted`.

### S2.2 Repository rules and policy checks

After the merge, fill your handle in `.github/CODEOWNERS` and the contact in
`SECURITY.md`, and apply the settings:

```bash
gh repo edit ICMTeam/imce --enable-squash-merge --enable-merge-commit=false \
  --enable-rebase-merge=false --delete-branch-on-merge
```

In the repository settings, require a pull request and the `policy` check
before merging to `main`, if the organisation's plan enforces branch rules on
private repositories.

## Weeks 1 and 2

### S3.1 Build policy and layer skeleton

Starts only when ADR 0002 and ADR 0003 are `Accepted`; the script checks.

### S3.2 Architecture tests

The standard loop.

### S3.3 CPU continuous integration

Acceptance tests T5 and T6 are yours. T5 is the green run of the pull
request. T6 is the red proof:

```bash
git switch -c ci-proof
# add  #include "imce/engine/stack.h"  to kernels/src/stack.cc
git commit -am "S3.3: red proof, do not merge" && git push -u origin HEAD
gh pr create --draft --title "S3.3: red proof, do not merge" --body "Expect IMCE-A1."
gh pr checks --watch
gh pr close --delete-branch && git switch main && git branch -D ci-proof
```

### S3.4 CUDA build path and GPU runner

Before S3.4, the lead must reconcile its same-repository PR trigger
with the reviewed-commit requirement in PLAN. Keep the runner offline
until admission is restricted to authorised revisions. Verify that an
unreviewed PR cannot schedule work on the host and a lead-approved SHA
passes the existing GPU acceptance tests.

Run on the computer with the RTX 3060. Register the self-hosted runner
yourself, as `docs/gpu-runner.md` will describe, then push and check
`gh run list --workflow gpu.yml --limit 1`.

### S4.1 Agent workflow hardening

The standard loop. Its material is the reports in `.imce/reports/`, so do
not delete that folder before this unit.

## Weeks 2 and 3

### S5.1, S5.2, S5.3 Engine contracts

Before each, review the field table and merge any specification revision
before implementation. S5.1 also waits for ADR 0009. After S5.3 set
`docs/decisions/0005-*.md` to
`Accepted`.

### S6.1 Inventory of the reference code

Starts only when ADR 0004 is `Accepted`.

### S6.2 Port map

Afterwards read the overlap table and the `high` risks, then set
`docs/decisions/0006-*.md` to `Accepted`.

### S7.1 Benchmark catalogue v0

Before it, read and change the list of cases in the unit file. Afterwards
decide each `missing` reference and set `docs/decisions/0007-*.md` to
`Accepted`.

## Week 4

### S7.2 MdeMat export harness, S7.3 Export radiation and plasma references

Run on a computer with MATLAB and the MdeMat checkout that
`tools/fetch-refs.sh` made.

### S7.4 Exact-solution references

The standard loop. Acceptance test T6 is the verifier's: Codex re-derives
one formula by hand.

### M0.1 Gate M0 evidence and Phase 1 units

Afterwards decide the gate from `docs/gates/M0.md`, set its Status in
PLAN.md section 11, and tag:

```bash
git tag -a m0 -m "Gate M0: skeleton and contracts" && git push origin m0
```

## W5 and W6 governance units

After M0 and approval of ADR 0010, S4.3 demonstrates trusted validation
on real PR events. S4.4 tests isolated publication and recovery. Their
acceptance tables define the required evidence. Until rollout, the lead
checks the approved base spec and the PR head independently.
