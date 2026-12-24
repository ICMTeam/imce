SUBJECT: eaaa98e68f10da23de89ba2d5777a771d46083398d7758105d1220f825f52ddf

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
| F58. Raw-output independence tests do not establish the full claimed behavior | Fixed |
| F59. Validation accepts the gate-output directory as a source | Fixed |
| F60. Overlap checks can depend directly on deletable raw output | Fixed under the revised link-free operand contract |
| F61. The raw-output export refusal test never declares an export | Fixed |
| F62. The link regression establishes target independence without establishing that link text counts | Fixed |
| F63. The overlap regression uses an unsupported operand for `file_exists` and lacks an independent digest control | Fixed |

**No new blocking findings.** The incremental change preserves the previous dispositions and their scope qualifications.

## Incremental change

The requested range contains two commits.

| Commit | Change |
|---|---|
| `0d071ea8c6eb` | Records the previous validation, test round, accepting review, seals and glue. |
| `a49d694b73a0` | Adds the SPDX header and reopens CTX-OS for re-verification. |

`tests/os/test_raw_output.py:1` adds exactly the required line.

```python
# SPDX-License-Identifier: Apache-2.0
```

`cmake/ImceCheckSpdx.cmake:22–30,64–74` selects `#` for Python files and compares the first line against that exact licence declaration.

I independently removed the first line from the committed file in a read-only pipeline and calculated its Git blob ID. It equals the previous committed blob ID, `654675ce0954bf21662a7a516e8668d1880d1265`.

Consequently, every test body, assertion, fixture and expected value is byte-for-byte unchanged. The module docstring remains effective. The repair introduces no executable behavior and satisfies the applicable SPDX check by inspection.

## Acceptance and evidence

| Item | Assessment |
|---|---|
| A1 | Existing uncovered-module and plan-data refusal coverage remains intact. |
| A2 | Existing invalid-state, self-review, incompatible-overlap, stale-claim and oversized-brief tests remain intact. No assertion or independent expectation was weakened. |
| A3 | The unchanged CI workflow retains the required triggers, draft exclusion, validation, OS suite, overlap checks and stale-claim reporting. |

The three newly committed evidence records describe the previously reviewed implementation at `fd7179b3f23b442ff28c1558f4f5c6467d56f4dc`.

| Record | Recorded outcome |
|---|---|
| EVD-OS-VALIDATE-119 | Pass, 1,562 evidence records |
| EVD-OS-TESTS-120 | Pass, 393 tests in 189.096 seconds |
| EVD-OS-REVIEW-121 | Independent acceptance |

I confirmed the following.

- The validation excerpt's evidence count matches the committed inventory at `fd7179b`.
- The previous review report's SHA-256 matches EVD-OS-REVIEW-121. Its subject and concluding verdict agree with the record.
- The previous review covers every declared output and supports all three claims.
- The glue manifest's evidence entries agree with the corresponding records, including their tested-input and source digests.
- Independently recomputing the historical glue manifest's canonical SHA-256 produces `542a1f30a5e06f543d9302ee628e48b65d241e811d01644296849b2cbecad09f`, matching the manifest and run log.
- The CI workflow's SHA-256 matches EVD-OS-CI-11.
- The appended run-log entries agree with the evidence, sealing, gluing and subsequent reopening.

The historical review preceding the recorded test result is permitted by the current review-subject rules. The result names the same implementation and claim specifications.

## Scope and invariants

The net diff contains ten changed paths. The sole test-file change belongs to CTX-OS's declared `tests/os` output. The remaining changes are the node's own research records.

The lifecycle file returns to its original `active` state across the complete range. The individual commits confirm the intervening transition to `glued` and subsequent reopening. All three claims are again `proposed`.

I found no changes to engine code, layer relationships, engine invariants, dependencies, other nodes' evidence or acceptance specifications.

## Non-blocking observations

The previous glue manifest and seal hashes remain historical records of `fd7179b`. The changed test-file content requires fresh applicable evidence and sealing before CTX-OS can complete its current lifecycle. The brief correctly reports the outstanding requirements.

I excluded the uncommitted EVD-OS-VALIDATE-122 and accompanying run-log modification from this committed assessment. The current subject has no newly committed test-round result in the reviewed range.

The previous review's non-blocking observations about overlap operand handling and fixture controls remain unchanged.

I read `AGENTS.md` and `docs/OS.md`, ran the requested brief command, confirmed the subject and HEAD, and reviewed the committed incremental diff, both commit messages, relevant tests, policy check and records. I did not build the project, run CTest or execute the OS test suite.

VERDICT: accept
