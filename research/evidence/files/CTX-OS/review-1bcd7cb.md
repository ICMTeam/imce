SUBJECT: 3cffa1bb8dafd33fbe61b8dd3035ca71df0b526415a86a97156660a24956e3c2

Reviewer: codex (codex exec --sandbox read-only, reasoning effort medium; it wrote none of the node). Local paths are shortened to <repo> and <home>.

## Findings ledger

| Finding | State |
|---|---|
| F1. Historical manifest integrity | Fixed |
| F2. Legacy structural comparison | Fixed |
| F3. Legacy directory exports | Fixed |
| F4. Premature gate latches | Fixed under the previous finding's scope |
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
| F42. The export regression does not establish route binding | Withdrawn. The second lead decision excludes indirect spellings. |
| F43. Intermediate links can conceal a plan-data reference | Fixed by link refusal |
| F44. Absolute plan-data references escape evidence and seal refusal | Fixed |
| F45. Validation accepts exports through symbolic links | Fixed |
| F46. Validation overlooks prohibited default exports | Fixed |
| F47. Seal-key validation falls short of the lead's refusal rule | Fixed |
| F48. The required export normal-form refusal lacks regression coverage | Fixed for declared exports |
| F49. The rewritten tests weaken the claimed recording and sealing refusal coverage | Fixed |
| F50. The revised positive control no longer exercises sealing | Fixed |
| F51. Declared-input sealing refusal lacks the coverage asserted by the revised claim | Fixed |
| F52. Legacy-source exception accepts newly malformed records | Fixed |
| F53. Deletable raw output can enter material input hashes | Fixed for both reported scenarios |
| F54. Queue output can escape its required directory | Fixed for the reported scenarios |
| F55. Recording accepts tracked raw output | Fixed |
| F56. Decision documents can authorize whole-tree gates | Fixed |
| F57. Moved fixtures weaken existing exclusion regressions | Fixed |
| F58. Raw-output independence tests do not establish the full claimed behavior | Fixed for the previous scenarios |
| F59. Validation accepts the gate-output directory as a source | Fixed |
| F60. Overlap checks can depend directly on deletable raw output | Fixed under the revised link-free operand contract |
| F61. The raw-output export refusal test never declares an export | Fixed |
| F62. The link regression establishes target independence without establishing that link text counts | Fixed |
| F63. The overlap regression uses an unsupported operand for `file_exists` and lacks an independent digest control | Fixed |
| F64. Existing dependency-file reviews cease to count | **Open — blocking** |
| F65. Validation accepts a dependency record without a providers list | **Open — blocking** |
| F66. Dependency validation can read deletable raw output through a link | **Open — blocking** |
| F67. The intermediate-counterexample regression does not establish the claimed prompt behavior | **Open — blocking** |
| F68. Provider consumer parsing can accept unknown context IDs as known prefixes | **Open — blocking** |

## Blocking findings

### F64. Existing dependency-file reviews cease to count

**Locations:** `tools/imce_os/ops.py:101–103,349–357,385–394,1218–1231`, `tests/os/test_decisions_2026_12_27.py:127–159`.

The compatibility implementation handles historical tested-input and seal hashes through `tested_matches`. It misses the review subject itself.

A version-2 review subject includes `tested_hash` for each declared claim input. Before this repair, a declared `docs/dependencies.json` contributed its ordinary content hash. It now contributes the node-specific canonical digest. `accepted_subjects` recognizes the current formula and the older pre-2026-12-23 formula, but has no candidate for the immediately preceding version-2 formula using the plain dependency hash.

**Failing scenario:** This already occurs on the reviewed repository, without changing any provider entry. I inspected the recorded reviews and obtained the current subjects and blocker reports using the read-only context commands.

| Glued context | Recorded accepting subject prefix | Current subject prefix |
|---|---|---|
| CTX-DEPS | `58530a041f87` | `87e4ad04bcdb` |
| CTX-F-BLAS23 | `be4c47adab96` | `9277d58e6819` |
| CTX-F-FACTOR | `1670bd84a4de` | `ded092d00c15` |

Each context's blocker report explicitly reports no independent accepting review of its current subject. The corresponding records are EVD-DEPS-REVIEW-10, EVD-BLAS23-REVIEW-4 and EVD-FACTOR-REVIEW-9.

All three reviews recorded dependency hash `6c3ab1d920b7ba537cd7635c558107ed0007d7065ffc4a67894dc198bda62676`, which remains the SHA-256 of the current file.

The implementer's stale-claim trial cannot detect this defect. `claim_staleness` and the decisive review check are separate calculations.

The new historical fixture also misses it. `Fixture.deliver` defaults the declared claim inputs to the output folder (`tests/os/test_imce_os.py:202`). The fixture supplies `tested` without supplying `inputs`. Consequently, its review subject never includes the dependency record. Replacing evidence hashes and recomputing the seal fingerprint leaves that subject unaffected.

**Fix:** Reconstruct the preceding version-2 subject with the historical plain dependency digest when its committed version has the current node-specific view. Preserve every other subject component, including any retirement declarations. Require correspondence with the actual recorded subject.

Add a regression with the dependency file explicitly declared as a claim input and covered by both evidence and review. Construct an independent pre-decision subject and matching report. Verify health before any edit, after another consumer's edit and after an edit affecting the reviewed consumer. Check the three existing glued contexts as a repository-level compatibility control.

### F65. Validation accepts a dependency record without a providers list

**Locations:** `tools/imce_os/model.py:1062–1073,1085–1090`, `tests/os/test_decisions_2026_12_27.py:166–183`, `research/claims/CLM-OS-REFUSALS.yaml:121–124`.

The extended claim says validation refuses a file that is not an object with a list of providers.

`declared_providers` uses `data.get("providers", [])`. An absent property is silently converted to an empty list.

**Failing scenario:** Replace the dependency record in the validation fixture with `{}` or `{"tooling":[]}`. Neither contains a providers list. Both produce an empty collection of entries and no dependency validation problem.

The tests cover an object-valued `providers` property and an array-valued root, but omit the missing-property case.

**Fix:** Require an explicit list-valued `providers` property for current-record validation and add the missing-property refusal regression. If historical versions without that property need compatibility handling, distinguish historical interpretation from the current validation contract.

### F66. Dependency validation can read deletable raw output through a link

**Locations:** `tools/imce_os/model.py:1081–1087`, `docs/OS.md` under “Raw output”.

The newly added validator calls `is_file()` and `read_text()` on the dependency path without checking its route for symbolic links. Both operations follow links. The separate hashing implementation already checks the file and parent directory for links at `tools/imce_os/ops.py:135–137`.

**Failing scenario:** In an otherwise valid fixture whose claims do not declare the dependency file, make `docs/dependencies.json` a symbolic link to `../.imce-evidence/record.json`. Put malformed JSON in the ignored target.

Validation reports a dependency-record error. Delete the raw-output directory, leaving the link unchanged. `is_file()` now returns false and the validator returns without reporting that error.

Thus deleting disposable raw output changes validation's answer. This contradicts the existing raw-output independence claim and rule. It introduces a new route outside the previously repaired overlap handling.

**Fix:** Check the dependency path and its parents for links before any target-following existence check or read. Refuse linked routes consistently, including dangling links. Add a regression comparing validation with the target valid, malformed and absent, requiring the same link refusal throughout.

### F67. The intermediate-counterexample regression does not establish the claimed prompt behavior

**Locations:** `tests/os/test_decisions_2026_12_27.py:217–220`, `tools/imce_os/review.py:38–40,100`, `research/claims/CLM-OS-REFUSALS.yaml:123–125`.

The implementation currently expresses the lead decision correctly. The new test checks only that `review.BLOCKING_BAR` contains the phrase `relies on an intermediate overflow or underflow`.

**Failing scenario:** Change the prompt wording to say that a counterexample which relies on an intermediate overflow or underflow is blocking. Retain the existing non-blocking sentence for out-of-domain inputs.

The new assertion still passes. The existing assertion at `tests/os/test_raw_output.py:688` also still passes because the out-of-domain sentence retains `is non-blocking`.

The new test also never constructs the review prompt, so it cannot establish that the generated prompt includes this qualification.

**Fix:** Construct the prompt using `review.build_prompt`, as the existing numeric-domain test does. Assert the complete relationship between the intermediate-counterexample clause and its non-blocking disposition using an expectation independently taken from the lead decision.

### F68. Provider consumer parsing can accept unknown context IDs as known prefixes

**Locations:** `tools/imce_os/model.py:99,1059,1072–1073,1094–1098`, `tests/os/test_decisions_2026_12_27.py:166–175`.

The existing context-ID grammar permits uppercase letters, digits and hyphens after the first alphanumeric character. The new extractor uses a narrower grammar requiring a nonempty alphanumeric group after each hyphen. It also has no token-boundary check.

**Failing scenario:** In the supplied fixture, give a provider the consumer `core (CTX-CORE--UNKNOWN)`. `CTX-CORE--UNKNOWN` satisfies the repository's context-ID grammar and is absent from the fixture.

The new regular expression extracts only `CTX-CORE`. Validation accepts the entry and the dependency view attributes it to the existing node.

An unknown context has consequently escaped the exact refusal asserted by the extended claim.

**Fix:** Extract complete context tokens consistently with the repository's context-ID grammar before checking membership. Add refusal cases for unknown identifiers sharing a known prefix, including consecutive hyphens, and a positive control for a valid complete identifier.

## Acceptance and evidence

| Item | Assessment |
|---|---|
| A1 | Existing uncovered-module and plan-data refusal tests remain intact. The added dependency validator introduces F65, F66 and F68. |
| A2 | Existing refusal tests remain intact. The extended claim has the compatibility and regression gaps described above. |
| A3 | The unchanged CI workflow retains the required triggers, draft exclusion, validation, OS suite, overlap checks and stale-claim reporting. |

The historical CTX-OS evidence added since the previous reviewed commit records the preceding implementation at `a49d694b73a0`.

| Record | Recorded outcome |
|---|---|
| EVD-OS-VALIDATE-122 | Pass, 1,565 evidence records |
| EVD-OS-TESTS-123 | Pass, 393 tests in 198.210 seconds |
| EVD-OS-REVIEW-124 | Independent acceptance |

The previous report's SHA-256 matches its evidence record. The previous report subject agrees with that record. These results belong to the preceding implementation and do not establish a passing test round for the current repair.

## Scope and invariants

The requested historical range contains 399 changed paths, including intervening mainline integrations and generated status updates. I separated those integrations from the two repair-branch commits after `a158a463ec43`.

The repair branch changes nine paths. Six belong to CTX-OS's declared outputs, and the remaining three are its claim, lifecycle and run-log records. No existing OS test was edited or weakened. The new fixture expectations for provider membership and historical file SHA-256 values are independently specified.

The numeric-domain text, prompt and skill agree with the lead decision. The exported binding-rules section remains unchanged.

The repair branch introduces no engine implementation, layer, vendor API or engine-invariant changes.

## Non-blocking observations

- The dependency view uses parsed canonical JSON. Formatting and object-key ordering changes therefore leave its digest unchanged. The claim's phrase “any part of the file outside the provider entries” would be clearer if it explicitly referred to parsed content.
- The previous qualifications concerning unsupported indirect spellings and the production queue configuration remain applicable.
- I excluded the uncommitted EVD-OS-VALIDATE-125 and accompanying run-log modification that appeared during the review.

I read `AGENTS.md` and `docs/OS.md`, ran the requested brief command, confirmed the supplied subject and HEAD, and inspected the committed changes, relevant tests, evidence, review subjects and blocker reports. I did not build the project, run CTest or execute the OS test suite.

VERDICT: return
