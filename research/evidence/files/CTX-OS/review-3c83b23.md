SUBJECT: 94a2b4b19333c094cf59631c4f72b559944315c8148a390c511c93a0474c2968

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
| F19. Incorrect count of affected contexts | Fixed by appended clarification |
| F20. Autodev cannot stop its runner on normal lane completion | Fixed |
| F21. Clone-equivalence tests bypass the affected node's health calculation | Fixed |
| F22. The runner lock is scoped to a queue directory | Fixed under the documented production configuration |
| F23. Interrupted commands can overlap their retries | Fixed under the narrowed claim |
| F24. Distinct queued executions can resolve the same recorded failure | Fixed |
| F25. Release history accepts clone-local revision names | Fixed |
| F26. Ledger validation accepts malformed content | Fixed for the previously reported cases |
| F27. A retry can record output from the interrupted attempt | Fixed |
| F28. An unreachable annotated tag object can authorize release history | Fixed |
| F29. Ledger validation accepts invalid repository paths | Fixed |
| F30. The machine-wide runner cannot service submissions from another home | Fixed |
| F31. A tag-object ledger entry can still authorize a historical review | Fixed |
| F32. The cross-home test does not establish that each home finds every result | Fixed |
| F33. An unencodable commit object crashes ledger validation and regeneration | Fixed |
| F34. Regeneration can turn conflicting duplicate ledger entries into usable evidence | Fixed |
| F35. Regeneration retains a repeated key when one occurrence is malformed | Fixed |
| F36. Regeneration retains a disproved entry and reports its objects missing | Fixed |
| F37. A valid project-file edit can still invalidate CTX-OS claims | Fixed under the existing ownership qualification |
| F38. Context references can bind plan data through claim specifications | Fixed under the narrowed reference contract |
| F39. Tested symbolic links can bind plan data through their targets | Fixed by refusal at seal |
| F40. Export views can bind plan data through linked parents | Fixed for declared exports by refusal |
| F41. Validation overlooks non-normal plan-data seal keys | Fixed |
| F42. The export regression does not establish route binding | Withdrawn. The second lead decision excludes support for indirect spellings. |
| F43. Intermediate links can conceal a plan-data reference | Fixed by link refusal |
| F44. Absolute plan-data references escape evidence and seal refusal | Fixed |
| F45. Validation accepts exports through symbolic links | Fixed |
| F46. Validation overlooks prohibited default exports | Fixed |
| F47. Seal-key validation falls short of the lead's refusal rule | Fixed |
| F48. The required export normal-form refusal lacks regression coverage | Fixed for declared exports |
| F49. The rewritten tests weaken the claimed recording and sealing refusal coverage | Fixed |
| F50. The revised positive control no longer exercises sealing | **Fixed in this round** |
| F51. Declared-input sealing refusal lacks the coverage asserted by the revised claim | **Fixed in this round** |

**New findings:** None.

## Blocking findings

None. Both outstanding findings from EVD-OS-REVIEW-105 have been resolved. I found no regression in the incremental diff that reopens an earlier finding.

## Confirmed repairs

### F50. Successful sealing of a valid section reference

`tests/os/test_plan_data.py:222–230`
`tests/os/test_imce_os.py:182–215`
`tools/imce_os/ops.py:988–1008`

The positive control now performs the complete operation described by the test.

1. It creates `docs/guide.md` with the referenced heading.
2. It installs `docs/guide.md#rules` and requires clean validation.
3. It delivers the claim again using evidence tag `2`.
4. It checks that the persisted claim contains `input_hashes`.
5. It requires an empty staleness result and clean validation.

I inspected the delivery fixture. It records new test and review evidence against the current context, marks the claim verified and invokes `ops.seal_claim`. It preserves the installed document reference.

The second delivery therefore avoids relying on the original evidence recorded before the reference was installed.

A regression that accepts the reference during validation but rejects it during sealing would now fail this test. The negative cases from the previous round remain intact.

**F50 is fixed.**

### F51. Declared-input refusal during sealing

`tests/os/test_plan_data.py:149–194`
`tools/imce_os/ops.py:952–975`
`research/claims/CLM-OS-REFUSALS.yaml:74–83`

Each declared-input subtest now invokes `ops.seal_claim` on the proposed claim, requires a `StateError` containing the applicable declared-input diagnostic and reads the persisted claim to confirm that `input_hashes` remains absent.

The fixture covers all twelve declared-input cases.

| Category | Cases |
|---|---:|
| Plan-data roots and a context manifest | 4 |
| Direct link, linked parent and link onto plan data | 3 |
| Redundant or absolute spellings | 4 |
| Redundant spelling onto plan data | 1 |

The expected diagnostics are independently specified in the test. The regular expression requires the claim identifier and the relevant refusal message. An unrelated exception or a generic failure elsewhere in sealing would fail the assertion.

The proposed claim has no cited evidence. Consequently, the new assertions exercise the declared-input refusal independently of the separate tested-path refusal.

The previously reported scenario in which a proposed claim containing `research/project.yaml` could acquire a seal would now fail the test.

**F51 is fixed.**

## Evidence integrity

I independently reconstructed the previous and current review subjects using committed context content, claim specifications, declared material inputs and output hashes. Both matched their records. The current subject also matches the generated brief and the requested digest.

I independently recomputed the evidence source hashes, tested-input hashes and supporting claim specifications.

| Evidence | Tested paths | Assessment |
|---|---:|---|
| EVD-OS-REVIEW-105 | 17 | Match against `06e2980cf9c7` |
| EVD-OS-VALIDATE-104 | 23 | Match against `867c8c3cfc3b` |
| EVD-OS-TESTS-105 | 26 | Match against `867c8c3cfc3b` |
| EVD-OS-CI-11 | 1 | Match against the unchanged workflow and specification |

The two new passing records identify commit `867c8c3cfc3bea0811fa6d62c5fe91f3f9d2fedf`. The subsequent records commit changes evidence citations and research bookkeeping. It leaves the tested implementation, test content and claim specifications unchanged.

The validation result reports 145 contexts, nine covers, 22 overlaps, 91 claims, 1,540 evidence records and 33 modules. I independently checked that all 33 baseline modules have context assignments.

The recorded suite reports **347 passing tests in 326.052 seconds**. Both repaired tests appear with successful outcomes.

I compared the complete recorded output against the previous test round. The only differences are elapsed time and temporary-directory names in two cleanup warnings. The test identities, order and outcomes are unchanged. I found no unexpected recorded skip.

The retained manual CI evidence remains consistent with the committed workflow.

## Acceptance

| Item | Assessment |
|---|---|
| A1 | Pass. Recorded validation succeeded, baseline coverage is complete, and the existing plan-data refusal coverage remains intact. |
| A2 | Pass. The recorded suite passed, the required rejection categories remain covered, and F50 and F51 are resolved. |
| A3 | Pass. The unchanged workflow retains the required triggers, draft exclusion, validation, OS tests, overlap checks and stale-claim report. |
| Second lead decision, part (a) | Pass under the existing ownership qualification. The declared inputs and cited passing records avoid the three plan-data paths. |
| Second lead decision, part (b) | Pass. The refusal implementation is unchanged, and the additional declared-input sealing assertions establish the previously missing coverage. |

## Scope and invariants

I reviewed `06e2980cf9c7..3c83b231f473`, including the commit messages for `867c8c3` and `3c83b23`.

All ten changed paths belong to CTX-OS outputs or its own research records.

The sole executable test change is in `tests/os/test_plan_data.py`. The claim-file changes update evidence citations only. No production tool, acceptance text, claim specification, exported document or workflow changed.

The new assertions strengthen the tests. No existing assertion, refusal case or successful behavior was removed.

I found no engine-layer change, new dependency or engine-invariant violation.

## Non-blocking observations

- The recorded suite retains two temporary-directory cleanup warnings. Neither affected the recorded outcome.
- The default-export positive control at `tests/os/test_plan_data.py:256–258` checks for the absence of export diagnostics. Requiring an empty validation result would additionally establish that the fixture remains valid as a whole.
- The repository regression for CTX-OS plan-data independence could additionally inspect the tested paths of cited passing records. I checked those paths independently in this review.

## Conclusion

The incremental changes resolve both outstanding coverage defects. The records are consistent with the reviewed content, and the changes satisfy the stated blocking bar.

I conducted this review independently and read-only. I did not build the project, run CTest or execute the OS test suite. The test outcomes above are taken from the verified committed records.

VERDICT: accept
