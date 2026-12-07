# Commands

What is particular to each Phase 0 unit: where it runs, what the lead does
before and after, and the commands that differ from the standard loop.
[GETTING_STARTED.md](../GETTING_STARTED.md) explains the loop itself.

PLAN section 9.1 assigns the seven steps. For a worked example with the
current runner, follow GETTING_STARTED section 5. Use the final head SHA
for CI and review evidence, including Claude's independent review of
substantive Codex refinements.

## Unattended

```bash
tools/task.sh autopilot        # or: tools/task.sh autopilot 1
```

**Paused (PLAN 9.2).** Decision record 0008 is `Accepted`, but no
unattended run starts until S4.1 has brought the autopilot and
unit-record skills to the seven steps of PLAN 9.1 and you have accepted
a watched run. After that the runner works the loop above by itself up
to the pull request, has Codex verify, and records what you have merged.
Until S4.3 and S4.4 are both verified (ADR 0010) you supervise its
publication and check the SHA and review evidence by hand. Merging stays
yours. See GETTING_STARTED.md, section 6.

## S0.1 planning mandate

The lead authorised a planning branch, commit and PR from the approved
base. The ordinary start command requires an existing unit file and
cannot introduce S0.1. The lead extended the planning scope, including
S3.4, and accepted ADRs 0009 and 0010. The additional mandate at `eba8949`
covers ADR 0011, the A–D benchmark definitions, S6.2 and S7.3. Review
and publish the exact committed revision on PR #3. ADR 0011 and the
reduced application scope require a separate lead decision.

## S0.2 planning mandate

On 4 December 2026 the lead commissioned S0.2 to record the final
architecture baseline on branch `s0.2-final-architecture-and-roadmap`,
with commit, push and a planning PR. Codex reviews the committed head;
the lead merges, which makes ADR 0011 effective. ADRs 0012–0014 stay
Proposed.

On 6 December 2026, after Codex returned head `dd4b9b0`, the lead
mandated one consolidated correction on the same branch and PR #4,
carried out by Claude at the lead's choice: the review's blocking and
planning-relevant Important findings; fixed workspaces and saved,
revision-bound reviews; and the matching changes to the guides, the
instruction files, `tools/task.sh`, `tools/check_tasks.py` and the
unit-record skill. This extends the paths of S0.2 by `AGENTS.md`,
`CLAUDE.md` and `.claude/skills/unit-record/SKILL.md` for this PR only.
It grants no general change to the trusted-baseline rules. Codex
reviews the final head; the lead approves and merges.

On 7 December 2026, after Codex returned head `6c95155`, the lead
authorised a final targeted correction of that review's six Critical,
four Important and two Optional findings on the same branch and PR #4,
without reopening the architecture (S0.2, Specification items 11–15).
Publication follows the lead's process; the next review covers the
findings, the correction delta and the interfaces it touches.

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

Starts only after you have accepted ADR 0012 (PLAN 4.3). Its prototype
builds of the portable-layer candidates run in the S0.3 isolated build
environment, never on the GPU host. Afterwards edit `docs/decisions/0003-*.md` and `docs/dependencies.json`, set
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

### S3.4 CUDA build path and manual GPU verification

After review, the lead runs `tools/gpu-verify.sh <full-sha>` on the
reviewed head on the GPU host and attaches the log to the PR (T4). No
self-hosted runner is registered (PLAN 9.4).

### S0.3 Verify the hybrid execution compile model

Before it starts, fill in its Lead inputs: the compile-only method, the
location of the prototype sources, whether you will run T4, and the
isolated build environment (item 4). The implementer configures, builds
and runs the CPU binary only in that environment, never on the GPU host,
and does not run on the device (S0.3, host rule). Prepare the
environment before the unit starts: it gets a copy of the committed
tree, no GPU, no network and none of your credentials. If you name none,
you run T1 and T2 yourself on the reviewed head. If you run T4, use
`<full-sha>` of the reviewed head and attach the log. Afterwards decide
ADR 0012.

### S4.1 Agent workflow hardening

The standard loop. Its material is the reports in `../imce-reports/`.
Copy the `.imce/reports/` folders of older working trees there before
any of them is removed.

## Weeks 2 and 3

### S5.1, S5.2, S5.3 Engine contracts

Before each, review the field table and merge any specification revision
before implementation. S5.1 waits for accepted ADR 0011 and drafts ADR
0005; decide ADR 0005 (including cancellation) before S5.2 starts.

### S6.1 Port map for the M1 consumers

Starts only when ADR 0004 is `Accepted`. Afterwards read the overlap rows,
then decide `docs/decisions/0006-*.md`. S6.2 is cut.

### S7.1 Benchmark catalogue v0

Before it, read and change the list of cases in the unit file. Afterwards
decide `docs/decisions/0007-*.md` before S7.4 starts.

## Week 4

### S7.2, S7.3

Deferred by S0.2; not part of P0.

### S7.4 Exact-solution references

The standard loop. Acceptance test T6 is the verifier's: Codex re-derives
one formula of each family by hand.

### M0.1 Gate M0 evidence and Phase 1 units

Afterwards decide the gate from `docs/gates/M0.md`, set its Status in
PLAN.md section 11, and tag:

```bash
git tag -a m0 -m "Gate M0: skeleton and contracts" && git push origin m0
```

## W5 and W6 governance units

After M0, S4.3 demonstrates trusted validation
on real PR events. S4.4 tests isolated publication and recovery. Their
acceptance tables define the required evidence. Until rollout, the lead
checks the approved base spec and the PR head independently.
