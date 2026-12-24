SUBJECT: 0e98e6f1549af3942e4fc45fd05e1820fbfbd229fcda4f86bbd080c488c45669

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
| F60. Overlap checks can depend directly on deletable raw output | **Fixed under the revised link-free operand contract** |
| F61. The raw-output export refusal test never declares an export | Fixed |
| F62. The link regression establishes target independence without establishing that link text counts | Fixed |
| F63. The overlap regression uses an unsupported operand for `file_exists` and lacks an independent digest control | **Fixed** |

No new blocking findings.

## Confirmed repairs

### F60. Link routes through overlap operands

`tools/imce_os/model.py:429–432,1538–1551,1582–1584`  
`tools/imce_os/ops.py:840–843`  
`tests/os/test_raw_output.py:375–406,422–452`  
`docs/OS.md:331–336`

The revised contract requires overlap operands to be link-free repository paths in normal form outside raw output. Both structural validation and evaluation use `operand_problems`.

The distinction matters for the previous counterexample.

```text
alias -> .
.imce-evidence/exit -> ../core/api.json
```

For `alias/.imce-evidence/exit`, `_linked` examines `alias` itself and identifies the symbolic link before the evaluator attempts to load the interface. This remains true when `.imce-evidence/` is deleted. The outcome no longer depends on whether `raw_in_repository` detects the intermediate entry into raw output.

The original `core/route` counterexample is also refused because the final operand is a symbolic link. A dangling link remains detectable through `is_symlink()`.

The revised regressions exercise both validation and direct evaluation.

| Operand scenario | Coverage |
|---|---|
| Raw `file_exists.file` | Present and absent |
| Raw `digest_of.path` | Present and absent |
| Raw `value_is.file` | Present and absent |
| Raw `value_equal.left.file` | Present and absent |
| Linked parent entering raw output | Present and absent |
| Link route entering and leaving raw output | Present and absent |
| Previous `alias/.imce-evidence/exit` counterexample | Present and absent |
| Linked parent leading to an ordinary interface | Present and absent |
| Final link to an ordinary interface | Present and absent |
| Redundant, parent-traversal and absolute spellings | Present and absent |

Each refusal requires the appropriate diagnostic from validation and both `FAIL` and the expected reason from `run_check`.

The revised claim and documentation consistently describe the narrower contract. I found no committed overlap requiring a prohibited operand.

### F63. Independent digest expectations

`tests/os/test_raw_output.py:362–390,397–418`  
`tools/imce_os/ops.py:865–871`  
`tools/imce_os/model.py:720–732`

The ordinary interface control now computes its expected digest independently using `hashlib.sha256` over the bytes read from `time/api.json`.

The raw-output case independently computes the digest of `RAW_LOG` and writes those exact bytes with `write_bytes`. Its declared `/raw_digest` therefore matches the existing raw file. An evaluator that incorrectly allowed this operand could no longer satisfy the negative test through an incidental digest mismatch.

The regression additionally requires the raw-output refusal detail. This distinguishes the intended refusal from an ordinary comparison failure or an absent operand.

The valid `file_exists`, `digest_of` and `value_is` controls remain. Existing successful `value_equal` coverage remains in `tests/os/test_imce_os.py:522–535,2575–2583`.

Both outstanding parts of F63 are resolved.

## Acceptance and evidence

| Item | Assessment |
|---|---|
| A1 | Existing uncovered-module and plan-data refusal coverage remains intact. |
| A2 | Both incremental blockers are resolved. Existing invalid-state, self-review, incompatible-overlap, stale-claim and oversized-brief tests remain intact. |
| A3 | The unchanged CI workflow retains the required triggers, draft exclusion, validation, OS suite, overlap checks and stale-claim reporting. |
| Third lead decision, raw output | The revised operand contract closes the reported linked-route dependency. |
| Numeric domain and fetch timeout | Unchanged in this range. Previous assessment stands. |

The two newly committed evidence records correctly identify the previously reviewed implementation at `3e193ded469510e6ce1fff221b6ec9c06cdec29f` and its review subject.

| Record | Recorded outcome |
|---|---|
| EVD-OS-VALIDATE-116 | Pass |
| EVD-OS-REVIEW-118 | Return |

The committed review report's SHA-256 matches EVD-OS-REVIEW-118. Its subject and concluding verdict agree with the record. The two appended run-log entries agree with their respective evidence records.

The validation excerpt's count of 1,560 evidence records agrees with the preceding commit's evidence inventory. The CI workflow's SHA-256 matches EVD-OS-CI-11. Git lists no tracked paths under `.imce-evidence/`.

All three claims remain proposed. I excluded the uncommitted EVD-OS-VALIDATE-119 and associated run-log modification from the committed assessment. The current repair has no committed test-round result in this range. That remains an evidence requirement before sealing and gluing, consistent with the active lifecycle.

## Scope and invariants

The requested range contains one commit, `fd7179b3f23b`, with nine changed paths. The implementation, tests and documentation are within CTX-OS outputs. The remaining changes are the node's own claim, evidence and run records.

I found no engine-layer changes, engine-invariant violations, new third-party dependencies, changes to another node's evidence or removal of substantive claimed refusal coverage.

## Non-blocking observations

- `tools/imce_os/model.py:1554–1567` recursively collects `file` and `path` keys inside literal comparison values. The expanded refusal rule can reject an otherwise valid `value_is` constant containing a non-normal path string. Extracting operands according to check type would avoid this existing ambiguity.
- `tools/imce_os/model.py:1545–1551` still calls `raw_in_repository` after identifying a linked operand. Consequently, the previous alias example can acquire an additional raw-output diagnostic after deletion. The refusal and its symbolic-link reason remain consistent in both states. Returning immediately after identifying the prohibited link would avoid unnecessary route inspection.
- `tests/os/test_raw_output.py:383` suppresses directory-removal errors. An explicit absence assertion would make the two directory states more conclusive.
- `tests/os/test_raw_output.py:419–420` restores the base overlap and then checks for diagnostics naming `extra`, which no longer exists. Checking that the base fixture validates cleanly would provide a stronger positive control. Existing clean-fixture and compatible-overlap tests independently cover successful ordinary operation.
- `git diff --check` reports trailing spaces in the preserved historical review report. These are Markdown line breaks in the pinned document.

I read `AGENTS.md` and `docs/OS.md`, ran the requested brief command, and confirmed the subject and HEAD. I independently reviewed the committed incremental diff, commit message, relevant implementation, fixtures and records. Previously closed findings retain their dispositions where the incremental change does not affect them. I did not build the project, run CTest or execute the OS test suite.

VERDICT: accept
