SUBJECT: 8a06ba5e5a5ae5679d48eb681695f8b1a841c3d1803f899b675833bde3419705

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
| F17. Legacy reviews can authorize unreviewed failure retirements | Fixed |
| F18. An invalid named successor is accepted when an ordinary rerun exists | Fixed |
| F19. Incorrect count of affected contexts | Open, non-blocking |

**No new findings or blocking defects.**

## Incremental review

I reviewed `git diff 0df336f..c85236419ede` and all four commit messages in that range. The generated brief matches the requested HEAD and subject.

The sole change to CTX-OS outputs is `docs/decisions/README.md:22`. Its remaining changes are research bookkeeping and evidence. The other changes belong to CTX-SCOPE-2 and fall within that node's declared outputs and research records.

The OS implementation, tests, binding rules, exports and CI workflow remain unchanged from the previously reviewed commit `2f30d255aed2`. The repairs underlying F1–F18 remain intact. No test was weakened, and no layer or engine-invariant violation was introduced.

## Decision index

The new index entry correctly identifies ADR 0016, its filename, title, accepted status and owning node. These agree with `docs/decisions/0016-numerical-providers.md:1–8`.

I independently compared the linked decision filenames against the committed numbered decision files. The sets match exactly.

The existing validation at `tools/imce_os/model.py:874–881` checks both directions of this correspondence. The regression at `tests/os/test_repair.py:994–1010` uses independently specified fixture filenames and expected diagnostics for missing and unlisted records.

## Evidence integrity

I compared the recorded source SHA-256 values, tested-input hashes and claim specifications against the current repository.

| Evidence | Tested paths | Assessment |
|---|---:|---|
| EVD-OS-TESTS-79 | 27 | Match |
| EVD-OS-VALIDATE-80 | 22 | Match |
| EVD-OS-CI-11 | 1 | Match |

Both new records bind the requested subject and include the updated decisions directory. Their recorded commit `fa73e336b2ff` is consistent with the working-tree evidence mechanism.

The recorded suite preserves all 287 previous test identities in the same order. All passed in 43.276 seconds.

The previous review's source and claim specifications remain intact. Its tested-input hashes differ on exactly `docs/decisions/README.md`, correctly requiring this fresh review.

## Acceptance

| Item | Assessment |
|---|---|
| A1 | Pass. Recorded validation succeeded. Independent inspection confirms that all 33 baseline modules have context assignments. The updated decision index matches the committed records. |
| A2 | Pass. All 287 recorded tests passed. Existing refusal coverage and independent expectations remain unchanged. |
| A3 | Pass. The unchanged workflow retains the required triggers and checks. The retained successful CI evidence matches the workflow and current claim specification. |

## Non-blocking observations

**F19 remains open.** `tests/os/test_imce_os.py:2620` and `research/runs/CTX-OS.jsonl:49` still report 88 contexts. The repository contains 89 context manifests declaring the reference. Correct the explanatory comment and append a clarification to the historical run log if correcting that record. This discrepancy does not affect acceptance.

The recorded suite retains two temporary-directory cleanup warnings without test failures.

CTX-OS is active. Its existing seals are stale pending attachment of this review, resealing and gluing, as expected during re-verification.

I performed a read-only independent review of the committed changes and records. I did not build the project, run CTest or rerun the OS test suite.

VERDICT: accept
