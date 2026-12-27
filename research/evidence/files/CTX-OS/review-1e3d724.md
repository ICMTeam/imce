SUBJECT: 8f0bfea32c7d44a620e2a4cd063b3c900d18ef9f21f89a5cffd8282c28441157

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
| F72. Git cleanliness does not establish equality of tested bytes | Open — blocking |
| F73. Remote results can bind a different claim specification or prerequisite state | Open — blocking |
| F74. Remote commands can change their own tested inputs and still produce recordable results | Open — blocking |
| F75. A command without a final newline loses its exit status | Open — blocking |
| F76. The claim requires refusal of missing parallelism, which the runner accepts | Open — blocking |
| F77. Runner-failure tests derive their expected status from the implementation | Open — blocking |
| F78. The PATH and parallelism regression does not establish the full claimed command environment | Open — blocking |
| F79. The refusal regressions do not establish that every claimed refusal starts nothing | Open — blocking |
| F80. The dependency copy can change the active run's cache outside the remote lock | Open — blocking |
| F81. Runner launch failures can escape the promised failure protocol | Open — blocking |
| F82. The closing status line is indistinguishable from command output | Open — blocking |

## Blocking findings

### F72 — Git cleanliness does not establish equality of tested bytes

**Locations** — `tools/imce_os/remote.py:116–133`, `tools/imce_os/ops.py:717–725`, `tools/imce_os/model.py:444–465`, `.gitattributes:1`.

`check_clean` uses `git status --porcelain` as its entire comparison between the local tested content and HEAD. The recording machinery hashes raw working-tree bytes. Those comparisons have different semantics.

**Failing scenario**

1. A tracked text file under a tested directory has LF endings in HEAD.
2. The local working file has CRLF endings. The repository's `text=auto eol=lf` attribute allows Git's clean conversion to produce the original blob.
3. Git can report the file as clean. `run begin` nevertheless hashes the local CRLF bytes.
4. The remote checkout supplies LF bytes. The command passes there.
5. The local bytes remain unchanged, so `evidence add --begin` accepts the result against the CRLF content.

The same discrepancy is possible with a modified file marked assume-unchanged. `model.load` rejects skip-worktree entries but does not reject the ordinary lowercase `h` marker for assume-unchanged files.

A further ordinary case is a specifically named ignored file. `_hash_path_now` hashes a named regular file directly at `model.py:728–732`, whereas the runner's Git status omits ignored untracked files.

The runner's assertion at `remote.py:9–11` that its cleanliness check establishes what the begin digest binds is therefore false.

**Fix.** Compare the actual tested-input digests of the local tree and the remote checkout before execution, using the same hashing rules as evidence recording. Preserve the whole-tree and explicitly named path semantics. Add regressions for normalized text, an ignored file named directly, and an assume-unchanged file with modified bytes.

### F73 — Remote results can bind a different claim specification or prerequisite state

**Locations** — `tools/imce_os/remote.py:120–133,189–190,225–228`, `tools/imce_os/ops.py:707–725,829–849`, `tests/os/test_remote.py:127–131,213–222`.

The begin digest binds every claim's specification, prerequisite exports and prerequisite health. The runner checks only the supplied pathspecs when `--tested` is present. It never obtains the corresponding digest from the remote checkout.

**Failing scenario**

1. Commit a proposed claim and its test at HEAD.
2. Locally change the claim's acceptance statement or a reference it binds, leaving the tested code directory unchanged.
3. Take `run begin --tested core`.
4. Run a remote command that reads the claim or its reference, such as a validation or specification-driven test.
5. The remote checkout contains the old specification. The command passes against it.
6. Record the result locally without changing anything further. The begin digest still agrees, and the record acquires the new claim specification.

The change outside the tested directory is explicitly permitted by the new positive test. That is appropriate for unrelated scratch content, but not for material that the begin digest expressly binds.

This also applies to an uncommitted prerequisite export or health change that is otherwise eligible for recording.

**Fix.** Have the remote checkout calculate the same `ops.inputs_digest` as the local lane and require equality before running. Retain the existing positive control for an unrelated scratch file. Add separate negative cases for an edited claim specification and a changed prerequisite.

### F74 — Remote commands can change their own tested inputs and still produce recordable results

**Locations** — `tools/imce_os/remote.py:173–179,225–251`, `.claude/skills/imce-dev/SKILL.md:183–191`, `tools/imce_os/queue.py:421–446`.

The new instructions promise that a run changing its own inputs is refused. The existing queue computes the working checkout's digest before and after the command. The new remote runner does neither.

**Failing scenario**

A command rewrites `core/api.json` in the remote checkout, tests the rewritten file and prints a passing result. It exits zero. The remote runner accepts the closing status and returns zero.

The lane's local `core/api.json` was never changed. Consequently, the local begin digest still agrees at recording time. The passing result can be recorded against the original file, although the test consumed the rewritten file.

This requires no concurrent edit or abnormal Git configuration.

**Fix.** Calculate the remote digest immediately before and after execution, invalidating any cached state between calculations. If the command changes its tested inputs, claim specifications or prerequisites, return a runner failure and supply no recordable result. Add a fake-SSH regression that changes a tested file and otherwise exits successfully, alongside a command that writes only permitted build output.

### F75 — A command without a final newline loses its exit status

**Locations** — `tools/imce_os/remote.py:175–178,233–250`, `tests/os/test_remote.py:145–159`, `research/claims/CLM-OS-REFUSALS.yaml:146–148`.

The remote script prints its closing marker immediately after the command without first establishing a line boundary. The reader requires the entire last nonblank line to equal the closing marker.

**Failing scenario**

The command `printf OK` exits zero and writes two bytes without a newline. The final output line becomes:

```text
OK== remote exit status 0
```

The runner reports 255. Similarly, `printf failed; exit 3` loses the command's actual status of 3.

The existing commands that exercise status propagation happen to end their output with a newline or produce no output.

**Fix.** Frame the closing status independently of the command's final byte, for example by explicitly starting a new line before a uniquely identifiable trailer. Test successful and failing commands whose output lacks a trailing newline.

### F76 — The claim requires refusal of missing parallelism, which the runner accepts

**Locations** — `research/claims/CLM-OS-REFUSALS.yaml:137–140`, `tools/imce_os/remote.py:100–103,157–160`, `tests/os/test_remote.py:63–64,86–99`.

The claim says the tests demonstrate refusal of a missing or malformed host, remote root or parallelism.

`settings` accepts an absent `IMCE_REMOTE_JOBS`. It checks the value only when it is nonempty. The default positive fixture supplies no jobs value, so multiple successful tests actually establish that omission is accepted.

The settings refusal test supplies malformed parallelism `"x"` but never checks omission.

**Failing scenario.** A valid host and remote root with no jobs setting proceed to remote execution.

**Fix.** Resolve the contract explicitly. If jobs are optional, narrow the statement to require the host and root and to reject malformed parallelism when supplied. Add an explicit positive omission test. If jobs are mandatory, require them in settings and update the fixtures accordingly.

### F77 — Runner-failure tests derive their expected status from the implementation

**Locations** — `tests/os/test_remote.py:195–210`, `tools/imce_os/remote.py:62`, `research/claims/CLM-OS-REFUSALS.yaml:147–148`, `docs/OS.md:435–437`.

Both runner-failure assertions compare the result with `remote.RUNNER_FAILURE`, the same implementation constant used by the runner to select its return value.

**Failing scenario.** Change the implementation constant from 255 to 254. Both tests continue to pass while the documented protocol and the claim are false.

The command-status tests correctly use independently supplied expected values of 0, 3 and 5. The runner-failure tests need the same independence.

**Fix.** Assert literal `255` in both failure cases. Add a CLI-level runner-failure assertion using that independently specified value. Retain the diagnostic checks.

### F78 — The PATH and parallelism regression does not establish the full claimed command environment

**Locations** — `tests/os/test_remote.py:183–193`, `tools/imce_os/remote.py:155–160,167–175`, `research/claims/CLM-OS-REFUSALS.yaml:143–145`.

The PATH regression checks that a fake compiler's version appears in the header. The command itself only exports `CXX=g++-99` and prints two parallelism variables. Assigning a shell variable does not resolve or execute the named compiler.

**Failing scenario.** A runner that restores the original PATH immediately after generating the header would pass this test. The invoked command would be unable to find the configured compiler. Removing `IMCE_TIDY_JOBS` from the export also leaves every current assertion satisfied.

The runner documents three parallelism variables at `remote.py:38–39`.

**Fix.** Invoke the fake compiler inside the command and make its command-mode output distinguishable from its version probe. Assert that the command sees the configured executable and all three parallelism values. Check header contents separately from command output.

### F79 — The refusal regressions do not establish that every claimed refusal starts nothing

**Locations** — `tests/os/test_remote.py:85–111,127–141`, `research/claims/CLM-OS-REFUSALS.yaml:137–142`.

The new statement claims that the specified refusals occur before anything starts.

The modified and untracked tested-path cases check that the remote root and output log do not exist. Several other cases omit an equivalent observation.

- Settings cases call `remote.settings` directly. They cannot detect a regression that moves the settings check after remote setup in `run`.
- The whole-tree refusal follows a successful run and checks only for `StateError`.
- The existing-log refusal also follows a successful run and checks only the exception text.

**Failing scenario.** Move the second invocation's existing-log check after an SSH setup operation while preserving the same exception. The existing-log test still passes. The same issue applies to the whole-tree refusal.

The fixture already records every fake SSH invocation, so this behavior is directly observable.

**Fix.** For each claimed refusal, exercise `remote.run` with the invalid input and compare the fake SSH invocation log before and after. Also establish that no new local result was created and an existing destination retained its original bytes.

### F80 — The dependency copy can change the active run's cache outside the remote lock

**Locations** — `tools/imce_os/remote.py:145–149,202–226`, `docs/OS.md:430–434`, `tests/os/test_remote.py:175–181`.

The host's `flock` covers checkout and command execution. The rsync operation writes directly into the shared working checkout before acquiring that lock.

**Failing scenario**

1. Run A acquires the lock and begins a command that consumes a dependency archive from `.imce/dependencies`.
2. Run B, using the same remote root, completes setup and push while A is active.
3. Run B's rsync replaces an archive in A's working cache before B waits for the execution lock.
4. A subsequently consumes B's archive and can report a result under A's commit and log.

A second issue occurs even with sequential runs. Plain `rsync -a` normally selects files by size and modification time. A changed archive with the same size and preserved modification time can leave a stale remote copy. The fresh-destination test cannot distinguish these cases.

The documentation promises one run at a time per remote root and describes copying the dependency archives for that run. Sharing a live mutable cache outside the lock defeats that isolation.

**Fix.** Stage dependencies separately for each invocation, then install or select them under the same lock as checkout and execution. Check content equality where the supplied archive must be reproduced. Add a coordinated two-run fixture and an updated-archive fixture with equal size and modification time.

### F81 — Runner launch failures can escape the promised failure protocol

**Locations** — `tools/imce_os/remote.py:107–113,202–228`, `tools/imce_os/cli.py:438–446`, `research/claims/CLM-OS-REFUSALS.yaml:146–148`.

The code handles a subprocess that starts and returns a nonzero status. It does not handle ordinary operating-system errors when starting the subprocess. The CLI catches `StateError` only.

**Failing scenario.** Configure an SSH executable whose path does not exist. The log is opened and receives its first line. `_remote` then raises `FileNotFoundError`. The CLI exits through an uncaught exception, ordinarily with status 1, without the promised closing runner-failure note.

A missing rsync executable when dependencies are present has the same problem.

The fake broken SSH test supplies a working executable that exits 3, so it only covers the subprocess-return case.

**Fix.** Handle subprocess launch errors after log creation as runner failures, append a diagnostic and return 255. Add independent assertions for a missing SSH executable and a failed dependency-transfer launch.

### F82 — The closing status line is indistinguishable from command output

**Locations** — `tools/imce_os/remote.py:65,175–178,240–250`, `tests/os/test_remote.py:200–210`.

The completion protocol accepts a fixed string from the same output stream that carries arbitrary command output.

**Failing scenario**

1. A command prints `== remote exit status 0` as its last line, for example while displaying a previous runner log.
2. The actual wrapper trailer is lost.
3. The transport returns zero, as modeled by the existing cut-output fixture.
4. The reader treats the command's own line as the wrapper's closing status and returns success.

The existing fixture removes every line containing the marker, including any marker produced by the command. It cannot establish that the specific wrapper trailer was received.

This defeats the explicit claim that output without the runner's closing status line gives 255.

**Fix.** Use a per-invocation unpredictable trailer identifier or a separate completion channel. Check both the identifier and the status. Add a cut-output fixture that preserves a marker-shaped line from the command while removing only the wrapper's actual trailer.

## Verification of earlier findings

The previous accepted review remains applicable to F1–F71 with its stated qualifications.

The only change to an existing implementation implicated in the earlier queue findings is the extraction of `raw_destination` at `tools/imce_os/queue.py:252–279`. The checks for normal form, containment, existing destinations, symbolic links, plain directories, Git ignore status and tracking remain present. The caller still opens the destination exclusively and verifies the queued output digest.

The queue's process cleanup, retry handling, per-attempt publication and before/after digest checks remain intact. F20–F24, F27, F30, F32 and F54 therefore retain their earlier dispositions. The new remote runner has separate defects described above.

The dependency history traversal, compatibility comparisons and F71 sealing assertions are unchanged. The narrowed history contract remains in the claim. The previous report's SHA-256 agrees with `EVD-OS-REVIEW-132`.

No existing test was deleted, skipped or loosened in the CTX-OS implementation commits.

## Acceptance and evidence

| Item | Assessment |
|---|---|
| A1 | Existing uncovered-module and plan-data refusal coverage remains intact. No validation implementation changed. |
| A2 | Existing acceptance cases remain intact. The extended refusal claim has blocking implementation and regression-coverage defects described in F72–F82. |
| A3 | The unchanged `.github/workflows/ci.yml` retains the required triggers, draft exclusion, full-history checkout, validation, OS suite, overlap checks and stale-claim reporting. |

The committed CTX-OS records in the requested range establish the previous round's results.

| Record | Recorded outcome |
|---|---|
| EVD-OS-VALIDATE-131 | Pass, 1,755 evidence records |
| EVD-OS-TESTS-131 | Pass, 409 tests in 185.703 seconds |
| EVD-OS-REVIEW-132 | Accept, subject `2ae6ab646de2…` |

The previous claims were sealed and glued before the new lead decision reopened CTX-OS.

The current working directory also contains an uncommitted `EVD-OS-VALIDATE-133` and associated run-log event. I excluded these from the committed review range. No committed result for the new runner suite is present at the reviewed HEAD. Pending current-round evidence is not itself a reason for this return.

## Scope and invariants

The requested historical range includes 94 changed paths. Its intervening mainline commits include the preceding CTX-OS integration, a lead scheduling decision, CTX-K-GEOMETRY, CTX-K-LINOP and generated status updates.

The merge base with `origin/main` is `4535be3af4bd`. The two subsequent CTX-OS commits are:

- `7346551fa3ba` — reopen CTX-OS for the remote test runner.
- `1e3d724bc5b3` — runner, CLI, queue extraction, tests, documentation and claim changes.

Their eleven changed paths are within CTX-OS's declared outputs or its own research records. The intervening kernel changes belong to separately integrated mainline nodes with their own evidence, reviews and glue records. I found no CTX-OS branch ownership violation.

The runner introduces no engine-layer changes, vendor API calls or numerical implementation changes. The engine invariants and numeric-domain exceptions do not affect the findings.

## Non-blocking observations

- **Multi-lane execution remains local.** `research/project.yaml:6` permits three lanes. `docs/OS.md:451–460` and `.claude/skills/imce-dev/SKILL.md:172–182` still send multi-lane work to the existing queue, whose execution at `tools/imce_os/queue.py:427–430` remains local. The new general remote-execution instruction and the multi-lane procedure need reconciliation. The new claim specifically describes the remote runner's tests, so I have kept this operational discrepancy separate.
- **The shared push ref can cause avoidable failures.** Concurrent pushes can replace `refs/imce/run` before another invocation fetches it. The explicit captured commit passed to checkout and subsequent HEAD comparison prevent straightforward substitution of the newer commit. An unavailable requested object instead causes a runner failure. Per-invocation refs would improve reliability.
- **Remote-root redaction is incomplete on setup failures.** The streamed output is shortened at `remote.py:234`, but setup, push and rsync diagnostics at `remote.py:207,214,222–223` are written through `note` without the same replacement.
- **Retained build trees need disciplined use.** A test-only command can consume binaries from a previous checkout. Keeping `build/` is expressly documented and tested. Recorded compiled-test commands should include the required configure and build steps or otherwise establish artifact freshness.
- **The lead-decision run-log entry contains a host identifier.** `research/runs/CTX-OS.jsonl:172` quotes the lead's wording with a host alias despite the stated aim of keeping host-specific settings uncommitted. The executable configuration itself contains no committed production host setting.

I read `AGENTS.md` first, read `docs/OS.md`, ran the requested brief command, confirmed the supplied subject and HEAD, and inspected the committed changes, commit messages, relevant implementation, tests, workflow and records. I did not build the project, run CTest or execute the OS test suite.

VERDICT: return
