SUBJECT: d51b5b4b79ed4410aff3169078790768ce8ff7c5f34c50369fcb7ed5b15c26da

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
| F37. A valid project-file edit can still invalidate CTX-OS claims | Fixed under the ownership qualification carried forward from review 103 |
| F38. Context references can bind plan data through claim specifications | Fixed under the narrowed reference contract |
| F39. Tested symbolic links can bind plan data through their targets | Fixed by refusal at seal |
| F40. Export views can bind plan data through linked parents | Fixed for declared exports by refusal |
| F41. Validation overlooks non-normal plan-data seal keys | Fixed |
| F42. The export regression does not establish route binding | Withdrawn. The second lead decision excludes support for indirect spellings. |
| F43. Intermediate links can conceal a plan-data reference | Fixed by link refusal |
| F44. Absolute plan-data references escape evidence and seal refusal | Fixed |
| F45. Validation accepts exports through symbolic links | Fixed |
| F46. Validation overlooks prohibited default exports | **Fixed**, including literal `#` filenames and parents |
| F47. Seal-key validation falls short of the lead's refusal rule | Fixed |
| F48. The required export normal-form refusal lacks regression coverage | Fixed for declared exports |
| F49. The rewritten tests weaken the claimed recording and sealing refusal coverage | **Fixed** for the previously identified cases |
| F50. The revised positive control no longer exercises sealing | **New, blocking** |
| F51. Declared-input sealing refusal lacks the coverage asserted by the revised claim | **New, blocking** |

## Blocking findings

### F50. The revised positive control no longer exercises sealing

`tests/os/test_plan_data.py:193–196,219–222`  
`tests/os/test_imce_os.py:182–215`  
`tools/imce_os/ops.py:988–995`

The revised test explicitly describes its positive control as establishing that a document section reference seals. It writes `docs/guide.md`, installs `docs/guide.md#rules`, and calls only `validate`.

At `293a23adb537`, the equivalent positive control subsequently invoked `self.fx.deliver(...)` with that reference installed. The fixture records evidence and calls `ops.seal_claim`, so the previous version exercised successful sealing.

The current version moves delivery before the reference loop. This improves the negative cases, but removes the successful sealing operation from the positive control.

**Failing scenario**

Consider a regression that rejects sealing a valid document section reference in a context containing the fixture's ordinary and plan-data links, while continuing to accept that reference during validation.

1. Initial delivery succeeds because the context has no declared reference.
2. All negative cases receive their expected refusal.
3. The final document section reference passes validation.
4. The revised test finishes successfully without exercising the erroneous sealing behavior.

The previous positive control would have detected that regression.

Other tests at `tests/os/test_imce_os.py:1420–1427,1559–1568` exercise successful delivery with document references in different fixtures. They preserve general section-reference coverage. They do not execute the positive control described in this changed test.

Furthermore, simply calling `seal_claim` at line 222 would encounter evidence produced under the original reference specification. The evidence needs to be recorded against the valid document reference.

**Fix.** After installing the valid reference and checking validation, deliver the claim again with a fresh evidence tag, for example `tag="2"`. Assert that the resulting seal exists and that the claim is fresh. This retains the improved negative cases and restores the previous positive behavior.

### F51. Declared-input sealing refusal lacks the coverage asserted by the revised claim

`research/claims/CLM-OS-REFUSALS.yaml:74–83`  
`tests/os/test_plan_data.py:166–191,273–286`  
`tools/imce_os/ops.py:952–975`

The claim says the tests demonstrate that both `evidence add` and `claim seal` refuse claims whose declared inputs violate the plan-data rule, leaving no record or seal.

`test_a_claim_input` now checks validation and the recording diagnostic for every case. It never invokes `ops.seal_claim`.

The separate sealing loop supplies prohibited paths as additional **tested paths** while retaining `core` as the sole declared input. That exercises a different check in `seal_claim`.

The distinction matters because the implementation has separate refusal logic.

| Boundary | Implementation | Regression coverage |
|---|---|---|
| Declared input at recording | `ops.py:658–659` | Present |
| Context reference at sealing | `ops.py:972–974` | Present |
| Material tested path at sealing | `ops.py:967–971` | Present |
| Declared plan-data or non-normal input at sealing | `ops.py:960–962` | Missing from the claimed matrix |

The existing linked-input and bookkeeping tests at `tests/os/test_imce_os.py:2237–2250,2282–2293` cover specific declared-input refusals. They do not establish the declared plan-data and malformed-path cases.

**Failing scenario**

Suppose a regression permits a proposed claim without cited evidence to seal when its declared inputs include `research/project.yaml`. The regression leaves the recording checks, context-reference checks, cited-result checks and ordinary linked-input checks intact.

For the fixture in `test_a_claim_input`, the relevant claim would contain:

```yaml
status: proposed
inputs:
  - core
  - research/project.yaml
```

The revised test would observe the expected validation and recording failures, confirm that no evidence record appeared, and continue to the next case. It would never discover that sealing this claim writes `input_hashes`.

The tested-path sealing loop cannot detect this scenario because it supplies cited evidence and keeps the declared input valid.

The current implementation does refuse these declarations. The problem is that the recorded suite does not establish the full sealing behavior expressly attributed to it.

**Fix.** Extend each `test_a_claim_input` subtest to call `ops.seal_claim` on the proposed claim, require the corresponding declared-input diagnostic, and verify that `input_hashes` remains absent. The existing proposed-claim fixture and independently specified expected messages are sufficient.

## Confirmed repairs

### F46

`tools/imce_os/model.py:214–224` now distinguishes declared exports from default outputs consistently with `tools/imce_os/ops.py:419–435`.

Declared entries receive section splitting. Default entries retain the complete output spelling.

The new regressions at `tests/os/test_plan_data.py:233–253` cover the relevant cases.

| Default output | Expected result |
|---|---|
| `core/alias#plan` | Linked and plan-data diagnostics |
| `core/alias#current` | Linked diagnostic |
| `core/current#x/api.json` | Linked-parent diagnostic |
| `core/plain#name.json` | No export diagnostic |

Restoring the previous unconditional partition would lose the required diagnostics. The expected values are independently specified in the fixture.

I found no remaining instance of the reported literal-`#` validation defect.

### F49

`tests/os/test_plan_data.py:193–218` now exercises validation, recording and sealing for every prohibited reference spelling in the matrix, including the mapping-valued reference.

The test confirms the relevant refusal diagnostic, preserves the evidence-record set and verifies the absence of `input_hashes`.

The declared-input recording assertions at lines 181–191 now require the applicable diagnostic. An unrelated `StateError` no longer suffices.

These changes address the specific negative-test weaknesses reported in review 104. F50 concerns the positive control removed during that repair. F51 concerns the additional declared-input sealing behavior described by the claim.

## Evidence integrity

I independently reconstructed both review subjects from committed context content, claim specifications, declared material inputs and output hashes. Both matched their records. The current subject also matches the generated brief and requested digest.

I independently recomputed the evidence source hashes, tested-input hashes and supporting claim specifications.

| Evidence | Tested paths | Assessment |
|---|---:|---|
| EVD-OS-REVIEW-104 | 17 | Match against `293a23adb537` |
| EVD-OS-VALIDATE-103 | 23 | Match |
| EVD-OS-TESTS-104 | 26 | Match |
| EVD-OS-CI-11 | 1 | Match against the unchanged workflow and specification |

The two new passing records identify `ccb00a82de7492c42662d62c88aa7b296ef8556f`. The subsequent commit changes evidence citations and research bookkeeping. It leaves the tested implementation and tests unchanged.

The validation result reports 145 contexts, nine covers, 22 overlaps, 91 claims, 1,537 evidence records and 33 modules. I independently checked that all 33 baseline modules have context assignments.

The recorded suite reports **347 passing tests in 366.296 seconds**. Its 347 distinct test identities match the previous run in the same order. I found no unexpected recorded skip.

The retained manual CI evidence remains consistent with the committed workflow.

## Acceptance

| Item | Assessment |
|---|---|
| A1 | Pass. The recorded validation succeeded, baseline coverage is complete, and F46 is repaired. |
| A2 | **Return on the associated test claim.** The recorded suite passed, and the original required rejection categories remain covered. F50 and F51 identify discrepancies between the tests and the behavior attributed to them. |
| A3 | Pass. The unchanged workflow retains the required triggers, draft exclusion, validation, OS tests, overlap checks and stale-claim report. |
| Second lead decision, part (a) | Pass under the existing ownership qualification. The declared inputs and cited passing records avoid the three plan-data paths. |
| Second lead decision, part (b) | The implementation retains the required refusal checks. F51 identifies incomplete evidence for the additional declared-input sealing assertion. |

## Scope and invariants

I reviewed `293a23adb537..06e2980cf9c7`, including the commit messages for `ccb00a8` and `06e2980`.

All eleven changed paths belong to CTX-OS outputs or its own research records. The implementation change is confined to export validation. The exported binding rules and coding standard remain unchanged.

I found no engine-layer change, new dependency or engine-invariant violation.

## Non-blocking observations

- The default-export positive control checks for the absence of export diagnostics. Requiring an empty validation result would also establish that the fixture remains valid as a whole.
- The CTX-OS repository regression still checks declared inputs and outputs directly. Checking the cited passing records' tested paths would strengthen future protection of part (a).
- The recorded suite contains two temporary-directory cleanup warnings. Neither caused a recorded failure.

I conducted this incremental review read-only. I did not build the project, run CTest or execute the OS test suite. The blocking findings concern the committed test coverage. I found no new production-code defect in the export-validation repair.

VERDICT: return
