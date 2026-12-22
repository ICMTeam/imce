SUBJECT: 959f59d8874baf312394b0f50f43ca13d29f460b98b7d46a59a1d06c73fe8179

Reviewer: codex (codex exec --sandbox read-only, reasoning effort medium; it wrote none of the node). Local paths are shortened to <repo> and <home>.

## Findings ledger

| Finding | State |
|---|---|
| F1. Historical manifest integrity | Fixed |
| F2. Legacy structural comparison | Fixed |
| F3. Legacy directory exports | Fixed |
| F4. Premature gate latches | Fixed |
| F5. Historical cover identity | Fixed |
| F6. Untracked files through links | Fixed under the narrowed claim |
| F7. Legacy reviews after reruns | Fixed under the narrowed claim |
| F8. Integration evidence freshness | Fixed |
| F9. Independent compatibility expectations | Fixed |
| F10. Bookkeeping performance check | Fixed |
| F11. Export views discard extension content | Fixed |
| F12. Export views conceal missing inputs | Fixed |
| F13. Legacy subject reconstruction truncates valid candidates | Fixed |
| F14. Integration freshness tests conflate rejection reasons | Fixed for the claimed refusal behavior |
| F15. New review-subject behavior lacks the claimed regression coverage | Fixed |
| F16. Excluded files affect the digest through tracked links | Fixed |
| F17. Legacy reviews can authorize unreviewed failure retirements | **Fixed** |
| F18. An invalid named successor is accepted when an ordinary rerun exists | **Fixed** |

No new blocking findings.

## Verification of previous blockers

### F17. Legacy review authorization

`tools/imce_os/ops.py:318–323` now restricts accepted subjects to the current formula whenever any claim belonging to the node declares a retirement. The current formula binds the retirement list at lines 287–290.

I repeated the previous `CLM-ARRAY-SPACES` scenario in memory, including recalculating the claim fingerprint to simulate resealing.

- Before retirement, `EVD-ARRAY-REVIEW-10` qualifies.
- After naming `EVD-ARRAY-DEBUG-GCC-3` as the successor, the failure resolves but the historical review no longer qualifies.
- The resulting acceptance problem explicitly requires an independent review of the current subject.

The regression at `tests/os/test_repair.py:513–542` uses the independently constructed legacy fixture and checks both rejection of the earlier review and recognition of a fresh review.

**F17 is closed.**

### F18. Mandatory named successor qualification

`tools/imce_os/ops.py:1153–1171` now selects the named successor before considering ordinary reruns. The named successor must support the claim and satisfy the shared coverage, ordering, type, specification, prerequisite and tested-content checks.

I repeated the previous scenario and separately isolated successor freshness in memory.

| Scenario | Observed result |
|---|---|
| Qualifying named successor | Resolved |
| Earlier named successor with qualifying ordinary rerun | Unresolved |
| Stale named successor with qualifying ordinary rerun | Unresolved |
| Same stale successor with retirement removed | Resolved by ordinary rerun |

The earlier successor also produces an explicit unresolved-failure acceptance problem after recalculating the claim fingerprint.

The regression at `tests/os/test_repair.py:1095–1114` demonstrates that early and insufficiently covering successors cannot be rescued by an ordinary rerun. Its positive control establishes that a qualifying successor resolves the failure.

**F18 is closed.**

## Incremental scope and evidence

The requested range contains one commit, `545bf6a4360b`, changing twelve files. The changes remain within CTX-OS outputs and its research records.

The binding rules, declared exports, CI workflow and existing test implementations are unchanged. No layer or engine-invariant violation was introduced.

I checked the recorded source SHA-256 values, tested-input hashes and claim specifications against the current repository.

| Evidence | Tested paths | Assessment |
|---|---:|---|
| EVD-OS-VALIDATE-71 | 21 | Match |
| EVD-OS-TESTS-75 | 26 | Match |
| EVD-OS-CI-11 | 1 | Match |

Both new results bind the requested subject. Their recorded commit is the parent `1ab1a8fe0703`, consistent with the working-tree evidence mechanism. The previous review's source hash also matches its record.

The recorded suite retains all 284 previous test identities and adds exactly the two reported regressions. All 286 passed in 39.068 seconds. The added refusal expectations use explicit fixture conditions and expected outcomes. No test was weakened.

## Acceptance

| Item | Assessment |
|---|---|
| A1 | Pass. Recorded validation succeeded, and all 33 baseline modules have context assignments. |
| A2 | Pass. The recorded suite succeeds, and both previously identified refusal defects are corrected. |
| A3 | Pass. The unchanged workflow and retained CI evidence support the specified triggers and checks. |

## Non-blocking observations

- The final mutation at `tests/os/test_repair.py:1113` makes both the named successor and ordinary rerun stale. The preceding assertions independently exercise the ordinary-rerun bypass for early and narrow successors. I also confirmed the isolated stale-successor behavior in memory.
- The recorded suite retains two temporary-directory cleanup warnings without test failures.
- The three claims remain proposed, and the node remains active. Recording this review, verification, sealing and gluing are outstanding lifecycle steps.

The generated brief matches the requested digest at `545bf6a4360b`. I performed a read-only incremental review, including in-memory inspection of the affected predicates. I did not build the project, run CTest or rerun the OS suite.

VERDICT: accept
