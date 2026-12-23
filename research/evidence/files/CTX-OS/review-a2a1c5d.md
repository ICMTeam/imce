SUBJECT: f78bcd35a2c08fa175f7401166f96a6afb7457837a2fc6b841573b6c52a60995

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
| F19. Incorrect count of affected contexts | Open, non-blocking |
| F20. Autodev cannot stop its runner on normal lane completion | Fixed |
| F21. Clone-equivalence tests bypass the affected node's health calculation | Fixed |
| F22. The runner lock is scoped to a queue directory | Fixed. The default lock is independent of HOME and repository. |
| F23. Interrupted commands can overlap their retries | Open, blocking. Marked processes can escape detection without changing their environment. |
| F24. Distinct queued executions can resolve the same recorded failure | Fixed |
| F25. Release history accepts clone-local revision names | Fixed |
| F26. Ledger validation accepts malformed content | Fixed for the previously reported cases |
| F27. A retry can record output from the interrupted attempt | Fixed. Attempts use distinct output files. |
| F28. An unreachable annotated tag object can authorize release history | Fixed for release history. See F31 for the ledger fallback. |
| F29. Ledger validation accepts invalid repository paths | Fixed |
| F30. The machine-wide runner cannot service submissions from another home | New, blocking |
| F31. A tag-object ledger entry can still authorize a historical review | New, blocking |

## Blocking findings

### F23. Process supervision silently overlooks inaccessible marked processes

`tools/imce_os/queue.py:100–134,365–368,399–420`, `tests/os/test_queue.py:227–274`, `docs/OS.md:383–389`

`_marked()` treats every failure to read `/proc/<pid>/environ` as absence of the marker. `_end_marked()` consequently treats an empty result as proof that no request process survives.

Linux permits a process to make its environment inaccessible to an ordinary same-user runner without changing or removing the inherited environment. The recorded environment uses an unprivileged account.

**Failing scenario.** A request launches a worker in its own session, retains the inherited marker, sets its dumpable attribute to zero using `prctl(PR_SET_DUMPABLE, 0)`, and continues writing to the build directory. The runner is killed.

The replacement runner cannot read that worker's environment. It suppresses the permission error, terminates the visible request processes and begins the retry while the worker remains active.

The same omission permits a completed shell to leave a worker running after the runner publishes its output and result.

The documented exception for replacing the whole environment does not cover this case. The worker retains the marker throughout.

The new regression establishes cleanup for an observable worker that starts a separate session and closes inherited nonstandard descriptors. It does not establish that the absence of readable markers proves the absence of surviving request processes.

**Fix.** Establish process ownership through a mechanism that can account for the complete request independently of access to individual environments. A managed Linux cgroup with verified empty membership is one option. Refuse to start another attempt or finalize an attempt when termination cannot be established. Add a regression with a separately sessioned worker that retains its environment while making it unreadable, and check its actual activity before the retry starts.

### F30. The machine-wide runner and the submission queue have different scopes

`tools/imce_os/queue.py:76–89,137–144,180–189,438–466`, `tests/os/test_queue.py:146–178`, `docs/OS.md:374–380`

The new lock correctly excludes another runner under a different `HOME`. However, each home still has its own request directory, submission lock and ID sequence. The runner enumerates only the request directory derived from its own home.

**Failing scenario.**

1. Start a persistent runner under home A.
2. Submit a request from home B, then submit another from home A.
3. Start the runner under home B.

The second runner is refused. The first runner executes A's later submission and never discovers B's earlier one. Both submission directories can independently allocate `000001`. B's `queue wait` can remain blocked indefinitely while the machine's runner is idle.

This contradicts both the documented behavior and the submission-order guarantee in `research/claims/CLM-OS-REFUSALS.yaml:56–60`.

The cross-repository test submits everything under one home. The new cross-home test submits nothing under the second home. Together they establish exclusion across homes without establishing that the single runner can service those homes.

**Fix.** Give the runner and submitters a common request-discovery and ordering mechanism independent of the session's home, with suitable access controls. Ensure `status`, `wait` and `result` address the same requests. Extend the cross-home fixture to submit interleaved requests from both homes and verify unique IDs, execution order, completion and result retrieval through the single runner.

### F31. The ledger fallback still accepts a tag-object ID as a historical commit

`tools/imce_os/history.py:183–198,216–222,249–256,275–293`, `tools/imce_os/cli.py:241–261`, `tools/imce_os/ops.py:357–370`, `tests/os/test_history.py:263–275`

The new object-type check correctly protects `reachable()`, `_object_file()` and release-history evaluation. The ordinary `digest_at()` fallback still returns a matching ledger entry for any syntactically valid unreachable object ID, including an annotated tag's ID.

`ledger_problems()` accepts the entry precisely because `reachable()` now rejects the tag. `history check` detects the non-commit when the object is available, but ordinary historical review reconstruction does not consult that result.

There is also a retention issue. `history record` initializes `kept` from the existing ledger and writes `{**kept, **found}`. An existing tag entry survives regeneration even when `_object_file()` refuses to recompute it.

**Failing scenario.** Use the legacy review fixture with an annotated tag pointing to the historical branch commit. Supply the tag-object ID as the review's commit and retain a ledger entry for that ID containing the correct historical page digest. Such an entry could have been obtained through the previous implementation's object reader, which allowed Git to peel tags.

The following decisions disagree.

- `history.reachable()` rejects the tag.
- `history.file_at()` returns no file.
- `history check` reports a non-commit object where it is available.
- `history.digest_at()` returns the ledger digest.
- Legacy review reconstruction can use that digest to reproduce the accepting subject.

The clone without the tag object can also consume the same ledger entry. Identical clone behavior does not establish the expanded claim that historical readers count no tag object.

The new regression checks `reachable()`, `history_covered()` and `file_at()`. It never exercises `digest_at()` with a ledger entry keyed by the tag.

**Fix.** Ensure that ledger entries used as historical commit evidence have independently verifiable commit identity even in clones lacking the original objects. Reject or remove entries known to identify non-commit objects during recording. Add a paired-repository regression with a matching tag-keyed ledger entry that exercises `digest_at()`, legacy review reconstruction, node health and regeneration. Preserve the valid unreachable-commit case.

## Confirmed repairs

- **F22.** The default runner lock is now `/tmp/imce-queue-locks/runner.lock`. The fixture shares a controlled lock directory across distinct homes and separately asserts the production default.
- **F23, partial.** The escaping-worker regression directly observes a surviving worker and checks its PID and continued activity. This is materially stronger than observing only the original shell's final output. The former `_stop_child()` polling defect has been removed.
- **F27.** Each attempt opens an exclusive, distinct output file. Publication uses `os.replace()` after command cleanup. An earlier descriptor therefore refers to a different inode from the retry's output. The SIGKILL fixture checks that the saved output excludes the recognizable first-attempt text.
- **F28.** The full ID of the deleted annotated tag is rejected by the release-history check in both repositories. The actual HEAD commit is independently expected to pass.
- **F29.** Ledger validation now delegates to `model._bad_path()`. The dot and embedded-NUL fixtures check validation failure, an empty usable ledger and a controlled `history check` failure.

## Evidence integrity

I independently recomputed source hashes, tested-input hashes with the applicable ownership exclusions, and supporting claim specifications.

| Evidence | Tested paths | Assessment |
|---|---:|---|
| EVD-OS-REVIEW-87 | 21 | Match against `e3597d81a160` |
| EVD-OS-VALIDATE-88 | 21 | Match against `a2a1c5d9fb3c` |
| EVD-OS-TESTS-89 | 26 | Match against `a2a1c5d9fb3c` |
| EVD-OS-CI-11 | 1 | Match against the unchanged workflow and specification |

EVD-OS-VALIDATE-88 and EVD-OS-TESTS-89 appeared in the working tree during this review. Their records name the requested commit and subject. I treated them as supplementary evidence outside the committed diff.

The completed suite record reports **317 passing tests in 123.420 seconds**. All 314 previous test identities remain. The three additions are the cross-home runner test and the two escaping-worker tests. I found no deleted, skipped or weakened existing test in the incremental diff.

The committed ledger's sole digest matches the raw SHA-256 of `docs/OS.md` at `56171562274e76519930be6c0fb5b8a4a3ad3879`. F31 concerns which additional entries the implementation accepts. I found no incorrect entry in the committed ledger.

## Acceptance

| Item | Assessment |
|---|---|
| A1 | Pass on recorded evidence. Validation reports success. All 33 baseline modules have context assignments. The previously reported ledger-path defects are repaired. |
| A2 | The recorded suite passes, including the required refusal categories. The expanded refusal and queue claim remains unsupported in the respects identified in F23, F30 and F31. |
| A3 | Pass. The unchanged workflow retains the required triggers and checks. Its retained evidence matches the workflow and claim specification. |

## Scope and non-blocking observations

I reviewed the committed range `e3597d81a160..a2a1c5d9fb3c` and both commit messages. All nine changed paths are CTX-OS outputs or its own research records. The exported binding rules and coding standard remain unchanged. I found no layer or engine-invariant violation and no regression in F1–F18 attributable to this round.

**F19 remains non-blocking.** The append-only reservation at `research/runs/CTX-OS.jsonl:49` records 88 contexts. I independently counted 89 matching context manifests at `e9805c195a8d`. An appended clarification would reconcile the record without rewriting history.

**Output-hash expectation.** `tests/os/test_queue.py:261` uses the same `model.sha256_bytes()` helper as the producer at `tools/imce_os/queue.py:428`. The helper currently delegates directly to `hashlib.sha256`. Computing the expected digest independently with `hashlib.sha256(output_path.read_bytes()).hexdigest()` would improve the regression and avoid text decoding.

**Ancestor expectation.** `tests/os/test_history.py:278–279` continues to compare the two computed ancestor answers without asserting the independently expected `False`. Separate release-history tests cover disallowed changes.

The recorded suite retains two temporary-directory cleanup warnings. Neither caused a test failure.

I conducted this independent review read-only. I did not build the project, run CTest or execute the OS test suite.

VERDICT: return
