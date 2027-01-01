---
name: imce-dev
description: Run one iteration of the IMCE autonomous development loop (docs/OS.md section 3). Picks the top ready node, carries it as far as possible, records the state and exits.
argument-hint: "[lane N] [CTX-ID]"
---

Run one iteration of the IMCE development loop. Arguments: $ARGUMENTS

Work without asking questions. Never stop at a problem: record it and
continue with the next possible step. Read `docs/OS.md` first; its binding
rules override anything below.

The plan is built in layer order (`docs/PLAN.md`): gate M0 foundation, M1
to M4 kernels, M5 solvers, M6 engine, M7 applications, M8 release. A node
takes inputs only from its own or an earlier gate, and `next` lists the
work in that order. Rules that keep the loop cheap without costing trust
(lead decision of 2026-12-23, `research/history/2026-12-23-lead-decision.md`):

- A result binds what each input node exports (its outputs, or the
  narrower `exports` its context declares), not the input's glue
  manifest: re-gluing unchanged exports reopens no consumer. CTX-OS
  exports only its binding rules and `docs/CODING_STANDARD.md`.
- A context's `gate`, `days` and `title` are scheduling, not content:
  moving a node reopens nothing.
- A gate that passed stays passed (latched). `next` offers a whole-tree
  run only for the earliest gate without a latched pass, once its members
  are glued and sound; the last gate keeps its history rule.
- Reviews judge content: recording the test round of an accepted review,
  or re-running a test on unchanged content, needs no new review.
- The run log is one file per node (`research/runs/<CTX>.jsonl`), and
  `docs/STATUS.md` is regenerated on `main` by CI after a merge: never
  commit it on a node branch.

## 1. Synchronise

Read `git branch --show-current` and use the first matching shell pattern,
including when the worktree is clean.

| Current branch | Action |
|---|---|
| `ctx/gate-repair-*` | `gate-repair` |
| `ctx/gate-M[0-9]*-*` | `gate` |
| `ctx/repair-*` | `repair` |
| `ctx/*` | `resume` |
| `*` | `choose` |

Resolve the reservation the same way for this worktree and for other
lanes. Use the local branch tip or the fetched remote tip as `ref`.

- A dated node repair (`ctx/repair-<date>`) reserves the context named in
  its `reservation` run-log event. For older branches read the `context`
  of the first `status:active` or `reverify` event added by the branch.
  Inspect just the added JSON lines with
  `git diff -U0 "$(git merge-base origin/main "$ref")" "$ref" -- 'research/runs/*.jsonl'`.
  For example, `ctx/repair-2026-12-09` reopened `CTX-OS`.
- Gate branches carry their gate ID, for example `M8`. For an older
  `ctx/gate-repair-<date>`, use the gate in the branch's repair log, or
  inspect `tools/imce-os next --json` in a detached worktree at the
  original reservation commit. The `gate-repair` item's `context` is the
  gate that was reserved. Omit that reservation from `--taken` during
  this lookup.

- **gate / gate-repair.** Keep this worktree and its existing reservation.
  Fetch `origin` and inspect the branch, its PR and its recorded results.
  If this tip was already integrated, finish cleanup and synchronise with
  main. Otherwise use the resolved gate in the corresponding procedure
  in step 2. Only a node ID goes to step 3.
- **repair.** Resume the resolved node at step 3 on the existing repair
  branch, using its lifecycle and evidence to pick up the unfinished work.
- **resume.** Continue the reserved node at step 3 until it is integrated
  (step 6) or blocked (step 7).
- **choose.** Run `git fetch origin`, `git switch --detach origin/main`
  and `tools/imce-os validate`, then go to step 2. If validation fails,
  identify the owning node and create `ctx/repair-<date>`. Reopen the node
  and record `tools/imce-os log reservation --context <CTX> --note "<branch>"`.
  Commit both records and push the reservation before starting the repair.
  Integrate the verified fix in step 6.

## 2. Choose

Fetch and list the `ctx/*` branches on origin other than yours
(`git ls-remote --heads origin 'ctx/*'`). Map ordinary node branches to
their context IDs. For dated repair and gate branches use the same
reservation lookup as step 1 on `origin/<branch>`. Pass the resolved
node or gate IDs to
`tools/imce-os next --json --taken <ID,ID,...>`. It skips
those nodes and any node whose outputs overlap theirs. Take the first item.

- `reverify`: re-run the node's tests and review for the stale claim, then
  record new evidence, re-seal and re-glue.
- `resume`: continue the node from its recorded state.
- `gate`: every member of the gate is glued. On resuming, check the
  receipt for this attempt and `tools/imce-os cover <gate>`. If its passing receipt
  covers this candidate (including history at M8), finish integrating it.
  Integrate a failure from this attempt and continue with `gate-repair`.
  If the run was interrupted before recording, move
  any partial, unpinned report from that attempt out of
  `research/evidence/files/`. Preserve recorded results. For an incomplete or outdated run,
  take a new begin token and run the entire suite on the current candidate.
  Use a reservation based on the current `origin/main`, including a
  repair branch with its re-glued owner, or a node branch rebased on
  `origin/main` when the node needs the gate before merge (CTX-H4-RELEASE). Take
  `B=$(tools/imce-os gate begin <gate>)` first (it refuses uncommitted
  changes other than receipts: commit the candidate first), then run the
  full suite (configure, build and test every preset, CPU and CUDA where
  the gate needs it) and the secret scan, save the output under
  `.imce-evidence/gates/` (untracked: raw output never enters the
  repository), scan that saved output too (a hit is a failing run). For a new standalone run, push `ctx/gate-<gate>-<date>`
  at once to reserve the run and any repair. A resumed run or repair
  keeps its existing branch. A node's merge candidate uses its node
  branch after the claims are sealed and the node is glued, since glue
  changes the tree. Record the result with `tools/imce-os evidence add
  EVD-GATE-<gate>-<n> --type test --by ci --gate <gate> --begin "$B" ...`
  (the last gate, the release, counts a pass only on the history it
  scanned: after the merge `next` offers it again, and you run it on a
  `ctx/gate-` branch from the `origin/main` tip with no other change;
  no `--supports`, no `--tested`: the inputs of a whole-tree run are
  every repository file but receipts, glue manifests, the run log and the
  status page). Record a failing run as `--verdict fail`. The record is
  refused if the suite changed the tree. The last step before every
  commit that will be integrated, gate or node branch alike, after every
  generated file and any redaction: `git add
  -A`, then secret-scan every staged file that differs from `origin/main`
  (`git diff --cached --name-only origin/main`, the receipt, run log and
  status page included). On a hit remove the passing receipt, record a
  failing run whose command and note name only the scan rule (redacted),
  regenerate and stage again, and scan again. Integrate the
  branch. A pass latches its gate and every earlier one: a later change
  does not reopen them; the next gate's run finds a regression, which
  `gate-repair` mends. Only the last gate's pass must be on the current
  history.
- `gate-repair`: for a new repair push `ctx/gate-repair-<gate>-<date>`
  first so other lanes can pass the gate ID in `--taken`. On this
  reservation identify the failing check and its owning node (the later
  node for a conflict). Record the gate, failing evidence ID and owner
  with `tools/imce-os log gate-repair --context <CTX> --note "..."`.
  Reopen the owner and take that node through steps 3–6.1. On resuming,
  use the logged owner, its lifecycle and evidence to continue its repair.
  Once evidence shows the repair was re-glued and the owner is sound,
  continue the `gate` procedure on this same branch. Integrate the new
  whole-tree result before releasing
  the reservation. For M8, repeat the history check on the merged tip as
  described above.
- `start`: run `git switch -c ctx/<lower-case id> origin/main` and
  `tools/imce-os context active <CTX> --implementer claude`. Commit and
  push at once (`git push -u origin HEAD`). If the push is refused because
  the branch exists, another lane took the node: choose again.

If a CTX-ID is given in the arguments, take that node instead.

## 3. Restrict and specify

1. Run `tools/imce-os context build <CTX>` and read
   `.ai/generated/<CTX>.md`. Read other files only where the brief points
   to them.
2. Write the acceptance tests before the implementation. Take expected
   values from references and exact solutions, never from the code under
   test.
   A node started after the lead decision of 2026-12-24 (third) states
   its numerical claims on the numeric domain of the brief (`docs/OS.md`,
   "Numeric domain") unless its acceptance states another: refuse O(1)
   checks outside it with a status and one test per refusal; do not scan
   array contents.

## 4. Implement and gather evidence

1. Implement inside `outputs.paths`. Write the node's interface files under
   `research/interfaces/`.
2. Write one claim per acceptance item (`research/claims/CLM-...yaml`)
   with `status: proposed` and `inputs` set to the paths the claim is
   about. Evidence can only support a claim that exists.
3. Builds and tests run one at a time on the machine (`docs/OS.md`
   section 3). With more than one lane, commit and submit each
   configuration to the queue instead of running it:
   `R=$(tools/imce-os queue submit --config <name> --tested <path>...
   --cmd <configure> --cmd <build> --cmd <test>)`; meanwhile do work that
   needs no build (the review of the same commit, records, writing). Then
   `tools/imce-os queue wait "$R"` and `tools/imce-os queue result "$R"
   --save .imce-evidence/<CTX>/<name>`, which prints the
   `evidence add` arguments, the runner's begin digest included; record
   with them as below. With one lane you may run the commands directly,
   on the remote test host through the runner (`docs/OS.md` section 3):
   before each test commit, take `B=$(tools/imce-os run begin --tested
   <the same paths you will pass as --tested>)`, run it with `tools/imce-os
   remote run --log .imce-evidence/<CTX>/<name> --tested <the same paths>
   --begin "$B" --cmd "<command>"`, and record its result, with the same
   command as `--cmd`,
   (step 4, with `--begin "$B"`) before running the next command that can
   change the tree. The verdict is the command's own outcome: record
   `--verdict pass` only when it exited 0 and its output says so, never
   from expectation. The record is refused if the run changed its own
   inputs: restore them and run again. Save the output under
   `.imce-evidence/<CTX>/`: untracked and ignored by Git, it may be
   deleted at any time (lead decision of 2026-12-24, third). The record
   keeps its SHA-256, size and an excerpt of at most 20 result lines; no
   check reads the file. Never commit raw output; only review reports and
   decisions are kept under `research/evidence/files/`.
4. Before recording anything (result, review or whole-tree run), run the
   same `evidence add` with `--dry-run`, which prints the exact record
   (only `recorded_at` and `commit` can differ when it is kept), and
   secret-scan that output (the record with its excerpt) and any report;
   redact a hit in the output or the arguments first (a record is
   immutable once made). A
   review report names exactly one `SUBJECT:` or is refused.
   Record each result with `tools/imce-os evidence add EVD-<node>-<what>`,
   passing `--type`, `--by`, `--verdict`, `--cmd`, `--source <raw output or report>`,
   `--tested <each output path and each declared claim input the result
   covers, by name (a parent directory does not count), and each path an
   earlier failure of the same command tested>`, `--supports <CLM>` and, when the same command runs in several
   configurations (compilers, devices), `--config <name>`. If an output
   extends an earlier node's output (a subdirectory of it), also run that
   earlier node's aggregate tests (for example the full build) and record
   them with `--tested <the earlier output>`: `glue` requires it.
   Record failures as `--verdict fail`. Never write evidence files by hand.
5. For device evidence, run on the remote test host with `tools/imce-os
   remote run --device` (an idle GPU, the pinned CUDA toolkit); the log
   header records the GPU, its driver, the toolchain, the command and the
   commit. Never name a GPU model in a test; the claim names the recorded
   device. CI runs only at milestones
   (`docs/OS.md` section 3): pushing a node branch runs nothing. For a CI
   result that a claim needs before the pull request, push, then start
   the workflow by hand (`gh workflow run <workflow> --ref <branch>`), and
   record the run once `gh run watch <id> --exit-status` has passed.
6. List the evidence in each claim. Commit to the node branch with message
   `<CTX>: <summary>` and push it.

## 5. Independent review

Review with Codex through `tools/imce-os review <CTX> [--notes <file>]
[--since <commit>] [--out <report>]`. The tool writes the prompt from its
template (the node and its review subject, the previous report as a
findings ledger to update, the diff since the commit it reviewed, the
blocking bar and the report format); `--notes` adds what changed and
`--print-prompt` shows it. An incremental round runs at medium effort, a
first review at high (`--effort` overrides; `--prompt-file` replaces the
template only when the template cannot say what is needed). It runs `codex exec --sandbox
read-only --json` with a watchdog on its own event stream (a first complete
JSON event within 2 minutes, then one at least every 10, at most 40
minutes, two retries; a report with no event is not trusted), accepts only
a report the recorder accepts (its `SUBJECT:` line first, one `VERDICT:`
declaration, the last line), and creates it under a free name in
`research/evidence/files/<CTX>/` (never over a report), with local paths
shortened and the reviewer named.

Keep each review short and decisive:

- **Mechanical checks first.** Run `tools/imce-os context blockers <CTX>`
  before asking for a review: only the unsealed claims and the latest
  review may remain. A claim cites only results on the current content:
  drop citations of superseded results (the records stay).
- **Incremental prompt.** The template already names the node, quotes
  the previous report, asks for its findings' state and gives the diff
  since the reviewed commit. Put what changed, and for an earlier node
  re-verified on this branch its re-verification range, in `--notes`.
- **Blocking bar.** Return only for a claim or acceptance item that is
  false as stated, a check weaker than its claim, a test that does not
  test what it claims, or an unsound record, in the environment of the
  recorded runs; anything else is listed as non-blocking. For a node
  started after the lead decision of 2026-12-24 (third), a counterexample
  outside the numeric domain (`docs/OS.md`, "Numeric domain", compiled
  into the brief) is non-blocking, and so is one that relies on an
  intermediate overflow or underflow (lead decision of 2026-12-27).
- **Document checks** (lead decision, 2026-12-12). A check that reads the
  structure of a Markdown document (sections, tables, list items) is judged
  on the documents as committed. That a CommonMark construct the documents
  do not use (setext or lone-`#` headings, other list-marker spacing, lazy
  continuations and similar) would be read differently by a renderer is
  non-blocking: the check need not be a CommonMark parser.
- **One pass.** Report every blocking defect, each with file:line, a
  failing scenario and the fix.
- **Pipeline.** Review the code as soon as a fix is committed, while its
  test round runs (the template tells the reviewer not to build or run
  ctest). The review subject holds the content, not the results, so once
  the round is recorded on the reviewed content no further review is
  needed: the tool checks mechanically that each cited result is on the
  current content and specification (seal, staleness, glue).

Record every report at once, a code pre-review included, so no report is
left unpinned: `tools/imce-os evidence add` (`--type review`, `--by codex`
or `claude-reviewer`, `--tested` every output of the node and every
declared input of its claims, `--supports` each claim). If Codex is
unavailable, start a fresh Agent subagent with only the brief, the diff and
`AGENTS.md`, and record it as `by: claude-reviewer`.

- **accept** (the final review): add it to the claims, set each claim to
  `status: verified` and run `tools/imce-os claim seal <CLM>`. If the seal
  refuses because an input changed, re-run the tests and the review.
- **return:** fix every finding and repeat steps 4–5. After two returns on
  the same finding, mark the node blocked with the finding.

When `next` offers repairs (`reverify`), take them in the order given: it
lists upstream nodes first and only nodes whose own inputs are sound. A
node re-glued with changed exports invalidates the results of the nodes
that consume it, which then appear as repairs in turn; a re-glue with the
same exports invalidates nothing.

If `glue` refuses because an overlap does not pass against an already
glued partner, the change spans both nodes: reopen the partner on this
branch, repair and re-verify both, and glue the upstream one first.

If your node had to edit a file owned by an earlier node (for example an
interface file it must extend), that earlier node is no longer sound.
Re-verify it on this branch before gluing yours: set it `active`, re-run
its tests, record new evidence and a new independent review, re-seal its
claims and run `tools/imce-os glue` on it. Then re-run your own results,
which are bound to its new exports.

## 6. Glue and integrate

1. Run `tools/imce-os glue <CTX>`. If it refuses, fix each blocker it names
   and run it again. Never edit the checks.
2. Commit and push. Do not regenerate or commit `docs/STATUS.md`: CI
   regenerates it on `main` after the merge.
3. Open the pull request with `gh pr create --fill`. Wait for CI with
   `gh pr checks --watch`, then merge with
   `gh pr merge --squash --delete-branch`.
4. If a commit, push or merge is refused by permissions, log it with
   `tools/imce-os log awaiting-merge --context <CTX> --note "<reason>"`
   and leave the PR open.

## 7. Blocked

If the node needs something no agent can produce, do two things:

- keep the work by pushing it as `blocked/<CTX>` and deleting its `ctx/`
  branch (a `ctx/` branch is a lane reservation; `blocked/` is not, so
  the lane is free again);
- on a fresh branch from `origin/main`, run `tools/imce-os context blocked
  <CTX> --reason "<exact missing input>"` and integrate only that change
  (`research/lifecycle/<CTX>.yaml` and the run log). Unreviewed content
  inside a covered build fails the gate (`unreviewed_extensions`).

Then return to step 2 with the next item, within the same iteration if
time allows.

## 8. End

End with a five-line summary:

- node;
- action;
- result;
- evidence IDs;
- what is next.
