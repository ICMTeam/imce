SUBJECT: 6e2d64e9c1a8af974c4ef5fa06bf22e953ba4c5ccfeb0e0f95f95a57f4b14b8f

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
| F73. Remote results can bind a different claim specification or prerequisite state | Fixed in the implementation. See F83 for regression coverage. |
| F74. Remote commands can change their own tested inputs and still produce recordable results | Fixed at the runner boundary |
| F75. A command without a final newline loses its exit status | Fixed |
| F76. The claim requires refusal of missing parallelism, which the runner accepts | Fixed by the revised contract and omission test |
| F77. Runner-failure tests derive their expected status from the implementation | Fixed |
| F78. The PATH and parallelism regression does not establish the full claimed command environment | Fixed |
| F79. The refusal regressions do not establish that every claimed refusal starts nothing | Fixed for the local refusals |
| F80. The dependency copy can change the active run's cache outside the remote lock | Fixed for the reported concurrency and content scenarios |
| F81. Runner launch failures can escape the promised failure protocol | Fixed for the reported launch errors |
| F82. The closing status line is indistinguishable from command output | Fixed |
| F83. Digest-mismatch tests do not establish that the command never executes | New — blocking |
| F84. The claimed failing-copy behavior lacks a regression | New — blocking |
| F85. A failing SSH or copy process can escape the 255 protocol through diagnostic decoding | New — blocking |
| F86. The revision removes existing positive and log-content assertions | New — non-blocking under the supplied blocking bar |

## Blocking findings

### F83 — Digest-mismatch tests do not establish that the command never executes

**Locations** — `tests/os/test_remote.py:183–187,199–226`, `tools/imce_os/remote.py:214–220`, `research/claims/CLM-OS-REFUSALS.yaml:145–148`.

The revised claim expressly says the tests show that the runner executes no command when the host's input digest differs from the local digest.

All four mismatch cases submit `true`. The shared assertion checks the failure status, the diagnostic and the absence of the runner-generated `== command output` heading.

That heading is emitted by the wrapper. Its absence is insufficient to establish whether the child command ran.

**Failing scenario**

Move the `bash -c` invocation before the initial digest comparison, leaving the command-output heading after the comparison. A mismatched run now executes `true`, obtains the mismatched digest, emits the expected diagnostic and exits 255 without printing the heading.

Every mismatch assertion still succeeds. An actual test command with side effects would have executed against the wrong inputs.

The committed implementation currently orders the comparison correctly. The defect is in the claimed regression coverage.

**Fix.** Give the command an independently observable side effect in a temporary directory outside the tested tree. Assert that the side effect is absent after each mismatch. Add a matching-digest positive control that executes the same command and establishes that the side effect is observable.

### F84 — The claimed failing-copy behavior lacks a regression

**Locations** — `research/claims/CLM-OS-REFUSALS.yaml:155–157`, `tests/os/test_remote.py:256–279`, `tools/imce_os/remote.py:190–194,264–270,286–291`.

The revised claim covers both a failing and an unstartable SSH or copy operation.

The SSH fixtures cover both conditions. The dependency-transfer fixture covers only an unstartable executable, by raising `FileNotFoundError` before rsync returns.

No fixture starts a dependency copy that returns a nonzero status. The successful archive-copy and concurrency tests do not exercise that branch.

**Failing scenario**

Change the copy handling so that an rsync process returning 23 is ignored, while retaining the existing exception handling for `FileNotFoundError`.

The missing-rsync test continues to pass. The successful-copy tests continue to pass. A run with a failed transfer can proceed with an old or incomplete cache.

The current implementation handles a conventional nonzero rsync result correctly, but the specified test evidence does not establish it.

**Fix.** Supply a failing rsync executable or a controlled subprocess result that returns a nonzero status after invocation. Assert literal 255, the copy-failure diagnostic and absence of an independently observable command side effect. Exercise the host installation failure separately if the claim is intended to encompass both copy stages.

### F85 — A failing SSH or copy process can escape the 255 protocol through diagnostic decoding

**Locations** — `tools/imce_os/remote.py:258–270,275–291`, `tools/imce_os/cli.py:446–450`, `research/claims/CLM-OS-REFUSALS.yaml:155–157`.

The new `call` helper captures subprocess output using `text=True` without specifying a decoding error policy. It catches `OSError` only.

Python decodes captured streams before returning the completed process. A decoding error therefore prevents the helper from inspecting the subprocess return code and calling `failure`.

**Failing scenario**

Use the existing fake-SSH mechanism with a setup executable that writes a non-UTF-8 byte to standard error and exits 3.

On a UTF-8 machine, decoding raises `UnicodeDecodeError`. The helper does not catch it, and the CLI's `StateError` handler does not catch it either.

The CLI exits through an exception, ordinarily with status 1. The opened log lacks the promised runner-failure closing note.

The same issue affects a failing rsync or push whose diagnostic contains an undecodable filename or other bytes.

This is within the claimed failing-process behavior and can be reproduced in the existing fake-host environment.

**Fix.** Capture setup, push and transfer diagnostics as bytes and decode them with an explicit replacement policy when constructing the diagnostic, or specify an appropriate `errors` policy on the subprocess call. Preserve remote-root shortening. Add a failing fake process that emits an invalid UTF-8 byte and assert status 255 and the closing failure note.

## Verification of the previous findings

### F72–F74 — Input identity

`tools/imce_os/remote.py:239–243` computes the same `ops.inputs_digest` used by `run begin` and checks an explicitly supplied begin digest.

The host then computes that digest in two separate tool invocations at lines 214 and 223. Both comparisons use the locally calculated digest. Separate invocations avoid reuse of the first calculation's in-process caches.

The digest at `tools/imce_os/ops.py:707–725` includes raw tested content, claim specifications, prerequisite exports and prerequisite health.

Consequently, the previously reported normalized-text, assume-unchanged, ignored-file, changed-specification and changed-prerequisite discrepancies are covered by the implementation. The tests directly exercise four of these cases. There is no separate normalized-text fixture, but that example is outside the revised claim's enumerated regression cases.

The rewritten-input and build-output cases at `tests/os/test_remote.py:228–236` distinguish a runner rejection from a successful command.

F83 concerns the separately asserted absence of command execution during an initial mismatch.

### F75–F79 — Status, settings and refusal coverage

- The wrapper establishes a line boundary before its closing status. The tests exercise successful and failing commands without a final newline.
- Parallelism is explicitly optional. The suite checks omission and malformed input.
- The independent test constant is assigned literal 255. The CLI test independently expects 255 for an unavailable SSH executable.
- The fake compiler supplies different probe and compilation output. The command invokes it and checks all three parallelism variables.
- Local refusal cases observe fake-SSH invocation history and destination contents. The existing destination retains its bytes.
- The replacement of implicit whole-tree mode with required tested paths is consistent across the CLI, implementation, documentation and revised claim.

### F80 — Dependency isolation

`tools/imce_os/remote.py:168–170,180–194,286–291` uses a per-invocation staging directory and installs its contents into the cache after acquiring the execution lock. Both transfer stages request checksum comparison.

The equal-size, equal-modification-time fixture changes the archive contents independently. The coordinated two-run fixture checks that the first command sees archive A while the second receives archive B.

`CMakePresets.json:18` confirms the default cache location described in the revised documentation.

The per-invocation push ref also addresses the previous shared-ref observation.

### F81–F82 — Launch errors and completion framing

The setup, push and transfer helper catches launch-time `OSError`. The streaming invocation has corresponding handling. The missing SSH and mocked missing rsync cases exercise the reported launch failures.

The wrapper uses a random 128-bit token, checks the transport status against the token-bearing trailer, and inserts a newline after command output. The cut-output fixture preserves the command's marker-shaped output while deleting the actual trailer.

F85 concerns a separate error during subprocess output decoding.

### F1–F71 — Earlier dispositions

The incremental range contains no changes to the earlier validation, sealing, historical compatibility, release-history, dependency parsing, queue execution or overlap implementations and their respective regression suites.

The binding rules and numeric-domain sections remain unchanged. The earlier dispositions therefore stand with their recorded qualifications.

## Acceptance and evidence

| Item | Assessment |
|---|---|
| A1 | Existing uncovered-module and plan-data refusal coverage remains intact. No relevant validation implementation changed. |
| A2 | Existing acceptance cases remain intact. The extended remote-runner claim has the blocking defects in F83–F85. |
| A3 | The unchanged `.github/workflows/ci.yml` retains the required triggers, draft exclusion, full-history checkout, validation, OS suite, overlap checks and stale-claim reporting. |

The committed records cover the previously reviewed implementation.

| Record | Recorded outcome |
|---|---|
| EVD-OS-VALIDATE-133 | Pass, 1,782 evidence records |
| EVD-OS-TESTS-133 | Pass, 421 tests in 195.213 seconds |
| EVD-OS-REVIEW-134 | Return, subject `8f0bfea32c7d…` |

The previous report's SHA-256 agrees with `EVD-OS-REVIEW-134`.

The working directory contains an uncommitted `EVD-OS-VALIDATE-135` and a modified run log. I excluded those changes from the committed review range. No committed result for the revised suite appears in this range. Pending current-round evidence is not itself a reason for this return.

## Scope and invariants

The requested range contains two commits.

- `e7ed9f2e3ef9` records round 133 and review 134 and redacts the host name.
- `25d642effc02` revises the remote runner, CLI, regression tests, instructions, documentation and refusal claim.

All eleven changed paths are declared CTX-OS outputs or its own research records. No other node's implementation or evidence was changed.

The revision introduces no engine-layer changes, vendor calls or numerical implementation changes. The engine invariants and numeric-domain exceptions do not affect these findings.

## Non-blocking observations

### F86 — Existing positive and log-content assertions were removed

**Locations** — `1e3d724bc5b3:tests/os/test_remote.py:127–131,145–159`, `25d642effc02:tests/os/test_remote.py:152–177,189–197,239–246`.

The previous suite explicitly established that an unrelated untracked scratch file outside the tested paths did not prevent execution. The revision removes that positive control together with the obsolete whole-tree behavior.

The previous suite also asserted that the logged command was present and that the successful and failing status lines appeared in the log. The revised suite checks return codes and several header fields, but drops those specific log assertions.

Restore the unrelated-scratch positive case independently of the removed whole-tree mode. Adapt the log assertions to the new completion format. These checks would preserve the earlier coverage without relying on a particular random token.

I have classified this separately because the revised claim does not expressly promise those particular observations.

### Other observations

- **Multi-lane execution remains local.** `research/project.yaml:6` permits three lanes. The multi-lane procedure still uses the local queue. The stated current single-lane operation avoids that discrepancy for the present round.
- **The dependency concurrency fixture has a timing assumption.** `tests/os/test_remote.py:338–342` counts SSH calls and then sleeps for half a second. Explicit synchronization at the waiting lock would make the fixture less sensitive to scheduling. A cleanup handler should also release the first command if an assertion fails before `go.touch()`.
- **Runner failure and recording remain separate operations.** `tools/imce_os/ops.py:784–834` accepts raw output based on its location, content and local input digest. It does not interpret the remote completion protocol. The operator must continue to exclude logs from runner failures, as the documented procedure requires.
- **Settings validation could be stricter.** `tools/imce_os/remote.py:85–87,112–127` uses regular-expression matching with `$`, which permits a terminal newline, and `isdigit()` followed by `int()`, which accepts different character sets. Full-string matching and an explicit ASCII integer grammar would make malformed settings handling more predictable.

I read `AGENTS.md` first, read `docs/OS.md`, ran the requested brief command, confirmed the supplied subject and HEAD, and inspected the committed incremental changes, commit messages, relevant implementation, tests, workflow and evidence. I did not build the project, run CTest or execute the OS test suite.

VERDICT: return
