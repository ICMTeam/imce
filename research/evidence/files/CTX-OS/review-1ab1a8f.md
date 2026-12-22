SUBJECT: 28708eedad462a7f0ab334276781c20f2978a6d31e5f7385a0a141e78fe36679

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
| F17. Legacy reviews can authorize unreviewed failure retirements | **New, blocking** |
| F18. An invalid named successor is accepted when an ordinary rerun exists | **New, blocking** |

## Blocking findings

### F17. Legacy reviews can authorize unreviewed failure retirements

**Locations:** `tools/imce_os/ops.py:318–323`, `348–352`, `1106–1114`, `docs/OS.md:127–132`.

The current review subject binds `retired_failures`. The legacy subjects accepted as alternatives omit it. Consequently, adding a retirement can change the current subject while leaving an older accepting review decisive.

I reproduced this with existing repository records using read-only, in-memory state inspection.

1. Add a retirement to `CLM-ARRAY-SPACES` naming `EVD-ARRAY-RELEASE-GCC-1` and successor `EVD-ARRAY-DEBUG-GCC-3`.
2. Compute the updated claim fingerprint in memory, representing the effect of resealing.
3. Check whether `EVD-ARRAY-REVIEW-10` remains decisive.

The old review's subject differs from the new subject. Nevertheless, `accepted_subjects` includes the old subject, and `acceptance_problems` returns an empty list. The reviewer never judged this retirement.

The manifest snapshot detects a change after gluing, but a subsequent seal and glue can reuse the historical review. That defeats the independent review safeguard on which the command and configuration exception depends.

**Fix:** When any claim of the node has a nonempty `retired_failures` list, accept only review subjects that bind those retirements. The simplest implementation is to exclude the pre-repair subject candidates in this case. Add a regression using the independent legacy-review fixture that demonstrates rejection after adding a retirement and acceptance after a fresh review.

### F18. An invalid named successor is accepted when an ordinary rerun exists

**Locations:** `tools/imce_os/model.py:1128–1136`, `tools/imce_os/ops.py:1154–1162`, `tests/os/test_repair.py:1046–1063`, `research/claims/CLM-OS-REFUSALS.yaml:10–14`.

The model checks the successor's verdict, type and claim support. The remaining conditions, including ordering, coverage and freshness, are checked only after ordinary resolution fails. A successful ordinary rerun bypasses those checks entirely.

I reproduced this with another in-memory variation of `CLM-ARRAY-SPACES`.

| Record | Recorded time |
|---|---|
| Named failure `EVD-ARRAY-RELEASE-GCC-1` | 2026-12-13 14:15:20 UTC |
| Named successor `EVD-ARRAY-DEBUG-CLANG-1` | 2026-12-13 14:13:39 UTC |

The named successor predates the failure. A later ordinary rerun already resolves the failure. With this retirement inserted and its fingerprint updated in memory, all three checks returned empty problem lists.

- `_retired_failure_problems`
- `unresolved_failures`
- `acceptance_problems`

The ordinary rerun legitimately resolves the counterexample. The additional declaration still makes a false assertion about its named successor, which the new rule requires to be a later qualifying pass.

The new ordering regression exercises a failure without an ordinary resolving pass. It misses this branch.

**Fix:** Check every declared retirement independently of ordinary resolution. Require its named successor to satisfy ordering, coverage, current specification, prerequisite and tested-content checks. Keep ordinary reruns available for failures without a retirement. Add regressions with an otherwise sufficient ordinary pass and an early, incomplete or stale named successor.

## P2 and the intended CTX-BUILD repair

The scope calculation in `required_retest` implements the documented narrowing correctly. It preserves exact named paths within the scope and requires scope paths below a tested directory to be named explicitly. It does not infer coverage from a directory hash.

For `EVD-BUILD-CI-6` and `CLM-BUILD-CHECKS`, I checked the actual intersection.

| Check | Result |
|---|---|
| Originally tested paths | 17 |
| Required paths under the new rule | 14 |
| Required paths missing from CI-58 | 0 |
| Excluded paths | `NOTICE`, `tests/os`, `tools` |
| Successor type and claim support | Match |
| Successor ordering | Later |
| Successor specification and tested hashes | Match |

The exclusion of those three paths is consistent with the narrowed CHECKS claim. The vendored attribution remains a separate acceptance responsibility.

The original CI failure concerned `imce.build.tidy.fixture_fails.header`. The replacement workflow records that fixture passing in `research/evidence/files/CTX-BUILD/ci-build-51161125917-once.log:558`.

**The proposed CI-6 → CI-58 succession is substantively defensible for CHECKS.** CI-58 preserves the unrelated GCC Release kernel failure. It establishes neither a successful whole-workflow run nor permission to integrate with failing CI.

The scoped rerun rule itself is consistent with P2. The two defects concern enforcement of the successor exception.

## Incremental scope and evidence

The requested range contains five commits, four concerning CTX-BUILD records and one implementing CTX-OS. I reviewed their messages and the relevant committed changes.

The CTX-OS changes remain within its outputs and research records. The binding-rules section, declared exports, existing tests and CI workflow are unchanged. No layer or engine-invariant violation was introduced.

I checked the source SHA-256 values, tested-input hashes and claim specifications against the current repository.

| Evidence | Tested paths | Assessment |
|---|---:|---|
| EVD-OS-VALIDATE-70 | 21 | Match |
| EVD-OS-TESTS-74 | 26 | Match |
| EVD-OS-CI-11 | 1 | Match |

Both new results bind the requested subject. They identify `b702a5237d02`, the parent commit at recording time, consistent with the working-tree evidence mechanism.

The recorded suite contains all 277 previous test identities and seven additions. All 284 passed in 39.185 seconds. The added expectations use explicit fixture data and expected outcomes. No existing test was weakened.

## Acceptance

| Item | Assessment |
|---|---|
| A1 | Pass. Recorded validation succeeded. All 33 baseline modules have context assignments. |
| A2 | Recorded suite passes. The extended refusal and review safeguards have the blocking gaps in F17 and F18. |
| A3 | Pass. The retained workflow and CI evidence support the required triggers and checks. |

## Non-blocking observations

- The three OS claims are proposed, and the node is active. The brief correctly identifies the outstanding review, verification and glue steps.
- CI-57's invalid source downloads remain documented and uncited. CI-58 supplies the actual logs.
- The recorded OS suite contains two temporary-directory cleanup warnings without test failures.

The generated brief matches the requested digest at `1ab1a8fe0703`. I performed a read-only review, including in-memory inspection of the failure and review predicates. I did not build the project, run CTest or rerun the OS suite.

VERDICT: return
