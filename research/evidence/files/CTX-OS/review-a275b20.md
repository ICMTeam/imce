SUBJECT: 9efe6a15eda721c47a99f34c19233dc437ace411a074c73107beccd1eec40029

Reviewer: codex (codex exec --sandbox read-only, reasoning effort high; it wrote none of the node). Local paths are shortened to <repo> and <home>.

## Findings ledger

| Finding | State |
|---|---|
| EVD-OS-REVIEW-65 | No previous findings to reopen. |
| F1. Historical manifest integrity | Open |
| F2. Legacy structural comparison | Open |
| F3. Legacy directory exports | Open |
| F4. Premature gate latches | Open |
| F5. Historical cover identity | Open |
| F6. Untracked files through links | Open |
| F7. Legacy reviews after reruns | Open |
| F8. Integration evidence freshness | Open |
| F9. Independent compatibility expectations | Open |
| F10. Bookkeeping performance check | Open |

## Blocking findings

**F1 — `tools/imce_os/ops.py:382–391`. Historical manifest hashes are trusted without verification.**

A committed intermediate manifest can retain an old `manifest_hash` while containing different output hashes. After a subsequent valid re-glue, the historical lookup accepts that intermediate manifest if its outputs match the current exports. A consumer's old evidence can consequently count against content it never tested. `manifest_problems()` checks only the present manifest.

Recompute each candidate's canonical hash without `manifest_hash`, verify its context ID, and discard inconsistent candidates. Add a regression with an altered historical manifest between two valid ones.

**F2 — `tools/imce_os/ops.py:247–257`. Legacy context matching is less strict than the hashes it replaces.**

Python mapping equality treats `true`, `1` and `1.0` as equal. An earlier committed context with `excluded: [1]` and `days: 2` qualifies for a current context with `excluded: [true]` and `days: 3`. The historical structure then supplies the old glue hash, fingerprint and review subject despite a non-scheduling change. The validator permits these values.

Compare canonical content hashes and deduplicate by canonical structural hash. Also require a committed version for the legacy fallback, as specified in `docs/OS.md:103–108`. The unconditional insertion of the working-tree structure currently bypasses that requirement.

**F3 — `tools/imce_os/ops.py:311–330`. An unchanged directory export loses its legacy binding.**

Suppose an earlier manifest records `core` as an output directory. Its owner subsequently declares `exports: [core]` and re-glues unchanged content. The old manifest already contains the required owned directory hash, but `history.file_at()` rejects directories. The consumer unnecessarily loses its evidence.

For an unanchored export exactly matching a recorded output, use its authenticated recorded hash directly. Reserve file reconstruction for section extraction. Test an unchanged directory and a changed directory.

**F4 — `tools/imce_os/ops.py:572–590,1326–1342`. A run can permanently latch work that did not exist when it ran.**

In the two-node fixture, record a passing M0 run while CTX-CORE is still planned and has no output. The recorder includes CTX-CORE in `cover_members`. Deliver and glue CTX-CORE afterwards. The old receipt now satisfies the latch, so M0 can pass without a whole-tree run containing its implementation.

The previous current-tree comparison prevented this. Require the covered members to be glued and sound when granting a latch, including earlier gates granted by a later run. Preserve failing receipts. Add a regression that delivers a previously absent member after the receipt.

**F5 — `tools/imce_os/ops.py:1307–1319`. Legacy gate membership uses the current cover mapping.**

If M0 formerly used `COV-A` and now uses `COV-B`, the lookup reads historical `COV-B` even if it belonged to another gate at that commit. Its additional members can make an old M0 receipt latch a cover it never covered.

Resolve the gate's historical cover through `research/project.yaml` at the recorded commit and verify the historical cover's gate and identity. Refuse an unreconstructable mapping.

**F6 — `tools/imce_os/model.py:427–428,435–441,530–531`. The tracked-only restriction is lost during link recursion.**

Commit a directory containing a tracked file and a tracked symbolic link to that directory. Adding an untracked file inside the directory changes the gate digest through `_link_digest()`, whose recursive `hash_path()` defaults to `tracked_only=False`. This contradicts P6 and the new refusal claim.

Propagate the tracked-only policy through link handling, including resolution of untracked targets. Test a tracked directory link with an untracked descendant and retain the separate `gate begin` refusal.

**F7 — `tools/imce_os/ops.py:205–233`. A rerun still invalidates an earlier accepted review.**

The legacy subject is reconstructed from every currently supported non-review result. For example, `EVD-FCORE-REVIEW-10` reconstructs from 37 results. Recording an additional passing rerun on identical content changes that set to 38. Neither the reconstructed legacy subject nor the new subject then matches the accepted report.

Recover the exact historical review material and result set, verify the original subject against them, and compare the reviewed content with the current content. Add a legacy-review regression that records and cites a rerun without another review.

**F8 — `tools/imce_os/ops.py:103–108,925–941`. The mechanical checks do not establish freshness for every integration result they count.**

An extension can have a verified claim backed by a unit test and a separate proposed claim citing an aggregate pass produced for an obsolete specification. With unchanged tested files, `integration_problems()` counts that aggregate pass. The prerequisite checks in `acceptance_problems()` examine only evidence cited by verified claims. The proposed claim's obsolete result can therefore satisfy the integration requirement.

Require integration evidence to be cited by a verified, fresh claim and to match its current specification and input exports. Test stale specification and stale prerequisite bindings separately. P7 makes this mechanical guarantee particularly important because results have left the review subject.

**F9 — `tests/os/test_repair.py:296–317`. The legacy fingerprint and subject expectations come from the implementation under review.**

The fixture creates the supposed old subject with `ops._legacy_subject()` and the old seal with `ops.claim_fingerprint(..., structure)`. An incorrect reconstruction that consistently omits a field can pass both sides of this test. The changed-question assertions also omit an assertion that the old review itself is rejected.

Use independently constructed legacy digests or pinned pre-repair records. Assert rejection separately for the glue hash, seal and review subject after a content change.

**F10 — `tests/os/test_repair.py:79–87`. The timing test accepts crashed commands.**

An immediate uncaught Python exception in `status` or `next` exits with code 1 and satisfies both assertions. The test consequently cannot establish the claimed completion of these commands. It also measures `status` without the write operation specified by P8.

Require successful exits for the repository commands, check their expected output, and exercise `status --write` in an isolated checkout. The existing repository validation test already requires successful validation.

## Non-blocking observations

- `tools/imce_os/review.py:46` breaks simultaneous-review ties by evidence ID. A simultaneous return can disappear from the incremental prompt even though the acceptance check correctly gives it precedence.
- `.claude/skills/imce-dev/SKILL.md:260–263` still says every re-glue invalidates consumers. This conflicts with P1.
- The P3 claim needs qualification for explicitly tested manifest paths. `CLM-OS-VALID` names `research/contexts`, whose directory hash still includes scheduling edits. Its existing byte-level coverage should be preserved.
- The new status-page job lacks the final staged secret scan specified in `docs/OS.md:258–260`. The workflow push restriction is separately recorded in the run log.

## Acceptance and records

- **A1** — Independently checked all 33 baseline modules against the 145 context manifests. Every baseline module has an assigned context.
- **A2** — The existing refusal cases remain represented, and the changed latch and review expectations follow the lead's intended policy. The defects above prevent accepting `CLM-OS-REFUSALS` as stated.
- **A3** — The committed workflow retains the required triggers and research-state steps. The new status-page job is restricted to pushes to main. The previous CI receipt predates this workflow change.

I independently reconstructed the 32 other glued nodes' legacy review subjects from their recorded values. All matched. The prior CTX-OS binding section and executable coding-standard file also match their historical bindings. These positive checks establish compatibility for the inspected records without resolving the counterexamples above.

The requested diff stays within CTX-OS outputs, its records and the shared workflow. No engine or layer changes were introduced. The later commit `66c1056` adds only run-log notes and is outside the judged range.

The prior validation, test, CI and review source digests match their records. They predate this repair and do not establish a passing current round. I did not build the project, run ctest or rerun the OS suite.

VERDICT: return
