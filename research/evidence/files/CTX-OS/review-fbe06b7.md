SUBJECT: 50053da10fc3924b873954eb431ba068e4370ba3c5a92edddc0dc8f0e02b4e21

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
| F64. Existing dependency-file reviews cease to count | Fixed for the reported version-2 subjects |
| F65. Validation accepts a dependency record without a providers list | Fixed |
| F66. Dependency validation can read deletable raw output through a link | Fixed |
| F67. The intermediate-counterexample regression does not establish the claimed prompt behavior | Fixed |
| F68. Provider consumer parsing can accept unknown context IDs as known prefixes | Fixed |
| F69. Earlier review subjects still lose dependency compatibility | Fixed |
| F70. Historical dependency reconstruction omits versions introduced by merge commits | Fixed under the explicitly narrowed history contract |
| F71. The merge regression does not exercise historical tested-input compatibility after the dependency edit | Fixed |
| F72. Git cleanliness does not establish equality of tested bytes | Fixed by the host digest comparison |
| F73. Remote results can bind a different claim specification or prerequisite state | Fixed, including the F83 regression coverage |
| F74. Remote commands can change their own tested inputs and still produce recordable results | Fixed at the runner boundary |
| F75. A command without a final newline loses its exit status | Fixed |
| F76. The claim requires refusal of missing parallelism, which the runner accepts | Fixed by the revised contract and omission test |
| F77. Runner-failure tests derive their expected status from the implementation | Fixed |
| F78. The PATH and parallelism regression does not establish the full claimed command environment | Fixed |
| F79. The refusal regressions do not establish that every claimed refusal starts nothing | Fixed for the local refusals |
| F80. The dependency copy can change the active run's cache outside the remote lock | Fixed for the reported concurrency and content scenarios |
| F81. Runner launch failures can escape the promised failure protocol | Fixed for the reported launch errors |
| F82. The closing status line is indistinguishable from command output | Fixed |
| F83. Digest-mismatch tests do not establish that the command never executes | Fixed |
| F84. The claimed failing-copy behavior lacks a regression | Fixed for transfer and installation failures |
| F85. A failing SSH or copy process can escape the 255 protocol through diagnostic decoding | Fixed |
| F86. The revision removes existing positive and log-content assertions | Fixed |
| F87. The expanded copy-failure claim exceeds the regression coverage for unstartable copies | Fixed |

**New blocking findings:** None.

## Verification of F87

### Local copy executable unavailable

`tests/os/test_remote.py:286–300` retains the controlled `FileNotFoundError` for the local `rsync` invocation and now submits an observable `touch` command.

The test independently checks all three required outcomes.

- Exit status 255.
- The diagnostic `copying the dependency archives could not start`.
- Absence of the command's execution mark.

The mark lies outside the tested tree. An erroneous continuation into command execution followed by returning the saved failure status would leave the mark and fail the test.

The implementation at `tools/imce_os/remote.py:264–272,288–298` returns the failure before launching the remote run.

### Host copy executable unavailable

`tests/os/test_remote.py:323–343` introduces a separate fixture with a restricted host execution PATH.

The fake SSH wrapper applies that PATH only to the run script identified by its runner-failure marker. Setup, Git push and archive staging retain their ordinary environment. The restricted directory provides the shell, Git, locking, directory creation and execution-mark tools while excluding `rsync`.

The installation sequence at `tools/imce_os/remote.py:190–194` creates the cache directory before attempting the unavailable executable. Its failure invokes the installation-specific failure handler before digest comparison or command execution.

The test independently checks the literal status 255, the installation diagnostic, absence of the execution mark and absence of the archive from the host cache.

This exercises the missing host executable separately from the existing invalid-cache-directory fixture. Both scenarios raised in review 138 are covered.

### Existing copy-failure coverage

The transfer returning status 23 and the installation into an invalid cache directory retain their assertions at `tests/os/test_remote.py:302–321`.

The diagnostic decoding regression remains at `tests/os/test_remote.py:345–351`. The successful archive-copy and same-size, same-time content-change controls remain at lines 378–391.

No existing refusal or successful-execution assertion was weakened.

## Earlier findings

The incremental range changes no production implementation, claim specification, acceptance text or workflow.

The historical compatibility, validation, sealing, overlap, dependency parsing, queue and release-history findings retain their previous dispositions and qualifications.

The remote runner's digest comparisons, execution lock, staging isolation, failure handling and completion framing are unchanged. The additional execution marks strengthen the refusal coverage without disturbing F72–F86.

## Acceptance and evidence

| Item | Assessment |
|---|---|
| A1 | Existing uncovered-module and plan-data refusal tests remain intact. |
| A2 | The five required refusal cases retain coverage. F87 is resolved. A fresh passing suite result remains required before sealing. |
| A3 | The unchanged CI workflow retains the required triggers, draft exclusion, full-history checkout, validation, OS tests, overlap checks and stale-claim reporting. |

The committed records concern the preceding implementation at `feeed3b35c32`.

| Record | Recorded outcome |
|---|---|
| EVD-OS-VALIDATE-137 | Pass, 1,788 evidence records |
| EVD-OS-TESTS-137 | Fail, 432 tests in 347.906 seconds, one failure |
| EVD-OS-REVIEW-138 | Return, subject `c98756b33729…` |

I checked the available raw validation and test logs against their recorded SHA-256 values. Both match. The previous review report also matches its recorded SHA-256. The three appended run-log entries agree with the recorded outcomes.

### Round 137 failure

The raw test log confirms that the sole failure occurred in `test_decisions_2026_12_27.RepositoryCompatibility.test_glued_nodes_naming_the_record_keep_their_records`, at `tests/os/test_decisions_2026_12_27.py:394`.

The unexpected blocker was:

> research/evidence/files/CTX-OS/review-feeed3b.md is not pinned by any evidence record; record or remove it

`research/evidence/EVD-OS-REVIEW-138.yaml:9–11` now pins that exact report with the matching digest. This supports the implementer's explanation of the failure. The compatibility assertion remains unchanged.

The failed run is honestly recorded. It remains an unresolved result until a qualifying passing rerun is recorded under the rules in `docs/OS.md`. The committed range contains no passing result for the revised suite, and the claims remain proposed. This review accepts the committed changes without certifying a subsequent test outcome.

## Scope and invariants

The requested range contains two commits.

- `45209c97e800` records round 137 and review 138.
- `fbe06b7dec7e` adds the missing copy-failure coverage and improves concurrency fixture cleanup.

All six changed paths belong to `tests/os` or CTX-OS's own research records. No other node's outputs or evidence changed.

The new expected statuses, diagnostics and filesystem observations are independent of the implementation. The diff removes no existing assertion. `git diff --check` reports no errors.

The revision introduces no engine-layer changes, numerical routines, vendor interfaces or dependencies. The engine invariants and numeric-domain exceptions do not affect the disposition.

## Non-blocking observations

### Concurrency fixture cleanup

`tests/os/test_remote.py:396–426` now registers cleanup that releases the first worker and joins both registered workers before normal temporary-directory cleanup. This addresses the previous assertion-failure cleanup concern.

The joins remain bounded at 60 seconds without checking `is_alive()`. A genuinely hung worker could therefore outlive cleanup. The synchronization also continues to rely on SSH invocation counts and a half-second delay. These are residual reliability concerns outside the reported blocking scenarios.

### Earlier operational observations

The parallelism grammar at `tools/imce_os/remote.py:122–124` remains unchanged. Documenting its accepted range and testing the boundaries would clarify the contract.

The earlier observations about multi-lane operation and operator responsibility for excluding runner-failure logs also remain unchanged.

---

I read `AGENTS.md` first, read `docs/OS.md`, ran the requested brief command, confirmed the supplied subject and HEAD, and reviewed the committed incremental diff, commit messages, relevant implementation, tests, workflow, evidence and available raw logs. I wrote none of the node. I did not build the project, run CTest or execute the OS test suite.

VERDICT: accept
