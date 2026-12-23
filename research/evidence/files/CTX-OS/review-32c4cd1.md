SUBJECT: bb523c3b10f0e44274b99f20bc24903a7c547f6c48bf783f21c6259a561848e8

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
| F19. Incorrect count of affected contexts | Open, non-blocking. The comment was corrected, the historical count remains inaccurate. |
| F20. Autodev cannot stop its runner on normal lane completion | Fixed |
| F21. Clone-equivalence tests bypass the affected node's health calculation | Fixed |
| F22. The runner lock is scoped to a queue directory | Open, blocking. The replacement lock is scoped to a home directory. |
| F23. Interrupted commands can overlap their retries | Open, blocking |
| F24. Distinct queued executions can resolve the same recorded failure | Fixed |
| F25. Release history accepts clone-local revision names | Fixed for names and abbreviations. See F28 for a remaining object-type defect. |
| F26. Ledger validation accepts malformed content | Fixed for JSON null, non-regular files and trailing newlines. See F29 for path validation. |
| F27. A retry can record output from the interrupted attempt | New, blocking |
| F28. An unreachable annotated tag object can authorize release history | New, blocking |
| F29. Ledger validation accepts invalid repository paths | New, blocking |

## Blocking findings

### F22. The runner lock remains dependent on the session's home directory

`tools/imce_os/queue.py:73–94,436–444`, `tests/os/test_queue.py:43–57,143–161`

The new queue coordinates repositories sharing the same home directory. Both execution locks and the queue directory derive from `Path.home()`, which follows `HOME` on the recorded Linux environment.

**Failing scenario.** Start two sessions on the same machine with different `HOME` values. Submit one request through each and start both runners. Each obtains its own runner and execution locks. Both commands can execute simultaneously.

The fixture itself demonstrates how to select an independent lock namespace through `HOME`. Its cross-repository regression gives both runners the same home, so it establishes only the narrower guarantee.

This contradicts the one-runner-per-machine requirement and `CLM-OS-REFUSALS` at lines 56–58.

**Fix.** Establish a shared execution authority independent of the session's home and repository, with appropriate ownership and permissions. Exercise competing runners with distinct homes against the same machine-level authority. Preserve test isolation through an explicitly controlled fixture mechanism.

### F23. Execution ownership does not cover every descendant

`tools/imce_os/queue.py:315–349,390–398,411–423`, `tests/os/test_queue.py:164–208`

Passing the execution descriptor to the immediate shell cannot guarantee that every descendant retains it. Python subprocesses, for example, ordinarily close inherited nonstandard descriptors when launching another executable.

Recovery also assumes every surviving process remains in the recorded process group. A descendant can start a separate session.

There is an additional cleanup defect. After `child.wait()` returns, `_stop_child()` checks `child.poll() is None`. That condition is false for the child just reaped, so the cleanup at line 398 never stops descendants left behind by a completed shell.

**Failing scenario.** Submit a Python driver that launches a long-running worker with the ordinary `close_fds=True` behavior and `start_new_session=True`, then waits for it. Kill the runner while the worker is active. The replacement runner terminates the recorded group, releasing the inherited execution lock. The worker survives in its own session without that descriptor. The retry begins while the first worker still writes into the build directory.

The new SIGKILL regression observes the original shell's final `echo`. Killing that shell suppresses the observation even when a descendant survives. The test therefore cannot establish the claim that no process of the earlier attempt remains active.

**Fix.** Supervise the complete process tree using a mechanism that retains execution ownership across descriptor closure and process-group changes. On Linux, an appropriately managed cgroup with verified empty membership is one option. Finalize results and permit retries only after confirming that the previous attempt has no surviving processes. Add a regression whose independently launched worker emits continuing activity and whose retry checks for that worker directly.

### F27. A retry can record output from the interrupted attempt

`tools/imce_os/queue.py:356–379,411–423`, `tests/os/test_queue.py:179–183,186–208`

The retry opens `output.log` with `"wb"` and writes its header before `_take_exec_lock()` has stopped or waited for the earlier attempt. The earlier processes retain descriptors referring to the same file.

**Failing scenario.** The original command produces substantial output and continues printing during termination. Kill its runner and start another runner. The retry truncates the file. The original process then writes through its existing descriptor at its previous file offset before recovery completes. Stale bytes can remain beyond the retry's shorter output.

The runner hashes the resulting mixed file and publishes that hash in `result.json`. `queue.result()` subsequently accepts the file because the stored hash agrees with its contaminated contents.

The orderly interruption test checks that earlier output disappeared. The abrupt-interruption regression writes its observations to a separate file and never checks the retried evidence log.

**Fix.** Acquire execution ownership before replacing the output file. Give every attempt a distinct output inode and publish only the completed attempt's output after its processes have terminated. Add a SIGKILL regression that emits recognizable first-attempt output during recovery and checks the complete saved evidence.

### F28. Release history can depend on an unreachable annotated tag object

`tools/imce_os/history.py:47–64`, `tools/imce_os/ops.py:1463–1470`, `tests/os/test_history.py:239–260`

The new check requires 40 lowercase hexadecimal characters and calls `git merge-base --is-ancestor`. Git accepts an annotated tag object in commit-oriented revision operations by peeling it to the referenced commit. Consequently, the check does not establish that the supplied object itself is a reachable commit.

**Failing scenario.** Create an annotated tag pointing at HEAD, retain its tag-object ID, then delete the tag reference. Use the tag-object ID as the release receipt's commit.

In the original repository, the tag object remains available. The ancestry check can peel it to HEAD, and the subsequent revision range contains no later commits. The receipt counts. A fresh single-branch clone lacking the deleted tag object rejects the same receipt.

This recreates the clone-dependent decision the history repair expressly prohibits. The existing negative cases use revision names, abbreviations and an actual unreachable commit. None uses the full ID of an unreachable tag object pointing to a reachable commit.

**Fix.** Require the object identified by the supplied ID to have type `commit` before testing ancestry. Apply the same rule to the historical readers. Add paired-repository regressions using a deleted annotated tag's object ID and the actual commit ID it references.

### F29. The ledger accepts paths that the repository's normal-path rule rejects

`tools/imce_os/history.py:225–240,257–269`, `tools/imce_os/model.py:779–781`, `tests/os/test_history.py:199–236`

The ledger's custom path predicate omits two checks implemented by `model._bad_path`: rejection of `"."` and embedded NUL characters.

**Failing scenario.** Give an otherwise correctly structured ledger entry the JSON path `"docs/\u0000OS.md"`, retaining the existing historical commit and a syntactically valid digest. The path survives normalization and passes `ledger_problems()`.

On the development repository, where that historical commit is available, `history check` subsequently passes the embedded NUL to a subprocess argument in `_object_file()`. Python raises `ValueError` before Git can examine the path. The historical reader catches `OSError` and `CalledProcessError`, excluding this exception.

The simpler path `"."` also passes the ledger validator despite being expressly invalid under the repository's normal-path predicate.

**Fix.** Reuse `model._bad_path()` for ledger entries. Add negative fixtures for both paths and verify that validation rejects them, the ledger supplies no usable entries, and `history check` reports a controlled format error.

## Confirmed repairs

- **F20.** `tools/autodev.sh:144–154` now waits for the recorded lane PIDs. The real-script fixture exercises normal completion, observes the queued request's successful result and verifies that another runner can acquire the lock.
- **F21.** `tests/os/test_history.py:92–113,147–174` genuinely glues CTX-TIME and CTX-USE. It establishes their expected unhealthy state without the ledger and healthy state with it, including scheduling and clone equivalence.
- **F24.** The runner executes the same joined shell expression that it records. The split and joined `cd core` cases now have identical execution semantics.
- **F25.** Ordinary revision names, abbreviated IDs and unreachable commit IDs are rejected in the paired fixture.
- **F26.** The absence sentinel and `fullmatch` checks address the previously identified malformed ledger cases.

## Evidence integrity

I checked the following records independently against their sources, tested-input hashes and supporting claim specifications.

| Evidence | Tested paths | Assessment |
|---|---:|---|
| EVD-OS-VALIDATE-85 | 21 | Match |
| EVD-OS-TESTS-86 | 26 | Match |
| EVD-OS-CI-11 | 1 | Match |

EVD-OS-VALIDATE-85 and EVD-OS-TESTS-86 appeared in the working tree during this review. Both name commit `32c4cd1b4c43` and remain outside the requested committed diff. I treated them as supplementary evidence for the reviewed content.

The recorded suite reports **314 passing tests in 144.234 seconds**. Of the 305 previous test identities, 304 remain unchanged. The remaining identity was replaced by the real-script autodev regression. Five of the additional executions come from inherited tests in `ReleaseHistory`.

The previous review's committed report hash matches EVD-OS-REVIEW-84. I also checked its tested-input hashes for the four output paths modified by this repair against their historical Git contents.

The committed ledger's sole digest still matches the historical `docs/OS.md` object's raw SHA-256.

## Acceptance

| Item | Assessment |
|---|---|
| A1 | Recorded validation passed. All 33 baseline modules have context assignments. The expanded ledger-format guarantee has the gap in F29. |
| A2 | Recorded suite passed. The expanded refusal and queue claim remains unsupported in the respects identified in F22, F23 and F27–F29. |
| A3 | Pass. The unchanged CI workflow retains the required triggers and checks. Its retained evidence matches the workflow and claim specification. |

## Scope and non-blocking observations

I reviewed the committed range `9fa541487e0c..32c4cd1b4c43` and both commit messages. All twelve changed paths are CTX-OS outputs or its own research records. The exported binding rules and coding standard remain unchanged. I found no layer or engine-invariant violation and no regression in F1–F18 attributable to this round.

**F19 remains non-blocking.** The revised comment no longer states a count. The historical reservation at `research/runs/CTX-OS.jsonl:49` still says 88. I independently counted 89 matching context manifests at `e9805c195a8d`. An appended clarification would reconcile the record without rewriting history.

The release-history test at `tests/os/test_history.py:259–260` compares two computed ancestor answers without asserting their independently expected value. Existing release tests provide separate coverage of receipt-only and disallowed history changes. An explicit expected `False` in this fixture would improve its diagnostic value.

The recorded suite retains two temporary-directory cleanup warnings. Neither caused a test failure.

I conducted this independent review read-only. I did not build the project, run CTest or execute the OS test suite.

VERDICT: return
