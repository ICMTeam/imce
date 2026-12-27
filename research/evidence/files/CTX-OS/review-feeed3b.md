SUBJECT: c98756b33729b15c1c4087e3e7049b16ea2291d1f307f704db0424ec555889ee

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
| F84. The claimed failing-copy behavior lacks a regression | Fixed for the previously requested transfer and installation failures |
| F85. A failing SSH or copy process can escape the 255 protocol through diagnostic decoding | Fixed |
| F86. The revision removes existing positive and log-content assertions | Fixed |
| F87. The expanded copy-failure claim exceeds the regression coverage for unstartable copies | New — blocking |

## Blocking finding

### F87 — The expanded copy-failure claim exceeds the regression coverage for unstartable copies

**Locations** — `research/claims/CLM-OS-REFUSALS.yaml:157–159`, `tests/os/test_remote.py:286–319`, `tools/imce_os/remote.py:190–194,264–272,288–298`.

The revised claim expressly covers failing or unstartable copies to the host or into its cache, including running no command.

The newly added tests establish this behavior for a local transfer returning 23 and for a host cache whose path is a regular file. Both use an observable command and assert that its mark remains absent.

The existing missing-rsync fixture at lines 286–298 still submits `true`. It checks status 255 and the launch diagnostic, without observing whether the submitted command executes.

The host installation fixture at lines 315–319 fails at `mkdir -p`, before the host's `rsync` is invoked. It therefore supplies no evidence about an unstartable host-side copy executable.

**Failing scenarios**

1. Suppose the runner mishandles a local rsync launch exception by continuing to the execution stage, then returning the saved failure status and diagnostic. The missing-rsync test still passes. The new nonzero-transfer test takes a different branch and also passes. A real command could execute against an old cache.
2. Suppose the host installation script treats a missing rsync executable as an optional cache update, while continuing to reject an invalid cache directory. The regular-file fixture still fails at `mkdir`, and every successful-copy fixture still finds rsync. The claimed refusal of an unstartable host copy remains untested.

The committed implementation currently returns immediately on the local launch error and uses a shell failure chain that rejects an unavailable host rsync. The defect is in the evidence asserted by the expanded claim.

**Fix.** Use the observable `touch` command in the missing-local-rsync fixture and assert that its mark remains absent. Add a host-side fixture that permits staging and cache-directory creation but makes the installation rsync unavailable. Assert literal 255, the installation diagnostic and absence of the command mark. A fake SSH wrapper can supply the host-side environment independently of the local transfer.

Alternatively, narrow the claim to the exact copy failure cases the tests establish.

## Verification of the previous findings

### F83 — Digest-mismatch execution

`tests/os/test_remote.py:187–201,215–244` now uses an independently observable side effect outside the tested tree.

All four mismatch cases submit that command and check that its mark remains absent. Matching-digest controls execute the same command, establish that the mark appears and remove it before the following refusal case.

These assertions would detect the execution-before-comparison scenario described in review 136.

The implementation at `tools/imce_os/remote.py:214–220` retains the correct comparison order.

### F84 — Started transfer and installation failures

`tests/os/test_remote.py:300–319` introduces two distinct failures.

- A controlled `CompletedProcess` supplies status 23 and a byte diagnostic for the transfer.
- A regular file occupies the host cache path, causing installation to fail before command execution.

Both cases independently expect 255, check the appropriate diagnostic and observe the absence of the command mark.

This resolves the original finding about a started transfer returning a nonzero status and the requested separate installation-stage failure. F87 concerns the additional breadth of the revised claim.

### F85 — Diagnostic decoding

`tools/imce_os/remote.py:264–272` now captures subprocess output as bytes. A failing process's standard error is decoded explicitly as UTF-8 with replacement.

The setup, push and transfer calls share this helper. The failure writer retains the remote-root substitution.

The fake SSH at `tests/os/test_remote.py:321–327` emits an invalid UTF-8 byte and exits 3. The test independently checks 255, the setup failure message and the closing runner-failure note.

The previously reported decoding exception is addressed.

### F86 — Restored assertions

The revision restores all three observations requested in review 136.

| Observation | Location |
|---|---|
| An unrelated untracked scratch file permits execution | `tests/os/test_remote.py:161–163` |
| The log contains the submitted command and successful token-bearing trailer | `tests/os/test_remote.py:212–213` |
| The log contains the failing command's output and status-3 trailer | `tests/os/test_remote.py:258–260` |

The expressions check the independently specified token format without deriving the expected token from the runner.

### F1–F82 — Earlier dispositions

The incremental range leaves the historical compatibility, validation, sealing, overlap, dependency parsing, queue and release-history implementations and their respective tests unchanged.

The remote runner retains its digest comparisons, execution lock, staging isolation, completion framing and command environment. The settings and failure-handling changes introduce no regression in those earlier findings.

The earlier dispositions stand with their recorded qualifications.

## Acceptance and evidence

| Item | Assessment |
|---|---|
| A1 | Existing uncovered-module and plan-data refusal coverage remains intact. |
| A2 | The five required acceptance cases retain coverage. The expanded remote-runner claim has the blocking coverage defect in F87. |
| A3 | The unchanged CI workflow retains the required triggers, draft exclusion, full-history checkout, validation, OS tests, overlap checks and stale-claim reporting. |

The committed evidence added in the requested range records the previous implementation at `25d642effc02`.

| Record | Recorded outcome |
|---|---|
| EVD-OS-VALIDATE-135 | Pass, 1,785 evidence records |
| EVD-OS-TESTS-135 | Pass, 429 tests in 420.904 seconds |
| EVD-OS-REVIEW-136 | Return, subject `6e2d64e9c1a8…` |

The previous report's SHA-256 agrees with its evidence record. The three appended run-log entries agree with the corresponding recorded outcomes.

The proposed claims and the brief correctly identify pending evidence and review requirements. No committed result for the revised suite appears in this range. I excluded the uncommitted `EVD-OS-VALIDATE-137` and accompanying run-log modification that appeared during the review. Pending current-round evidence is not a reason for this return.

## Scope and invariants

The requested range contains two commits.

- `cb462388f036` records round 135 and review 136.
- `feeed3b35c32` changes the remote runner, its tests and the refusal claim.

All eight changed paths belong to CTX-OS outputs or its own research records. No other node's implementation or evidence changed.

I found no weakened existing assertion in this incremental diff. The new failure status expectations and execution marks are independent of the implementation.

The revision changes no engine layers, numerical routines, vendor interfaces or external dependencies. The engine invariants and numeric-domain exceptions do not affect these findings.

## Non-blocking observations

### Parallelism range changed

`tools/imce_os/remote.py:122–124` replaces the previous upper bound of 1024 with a grammar accepting values through 9999 and rejecting leading zeros.

Full-string matching and the ASCII grammar address the previous malformed-input observation. The changed upper bound is an additional behavior change. Neither the acceptance nor the current claim specifies 1024 as a limit, so this is non-blocking. Documenting the intended range and testing its boundaries would make the contract clearer.

### Concurrency fixture cleanup remains susceptible to a race

`tests/os/test_remote.py:369–394` adds `addCleanup(go.touch)`, which improves the failure path. The fixture still relies on counting SSH invocations and sleeping for half a second.

If an assertion fails before the normal joins, cleanup can also remove the temporary directory before the worker observes the release file. A cleanup function that releases and joins started workers before removing their directories would be more reliable.

### Earlier operational observations

The multi-lane queue procedure and the separation between runner failure detection and evidence recording remain unchanged. The documented single-lane operation and operator responsibility for excluding runner-failure logs continue to apply.

---

I read `AGENTS.md` first, read `docs/OS.md`, ran the requested brief command, confirmed the supplied subject and HEAD, and inspected the committed incremental diff, commit messages, implementation, tests, workflow and evidence. I did not build the project, run CTest or execute the OS test suite.

VERDICT: return
