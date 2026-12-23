SUBJECT: 73c045fc05183fe956e123a44a38e6fcc7d99e2cdd838a2d764ba8b493727f14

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
| F20. Autodev cannot stop its runner on normal lane completion | New, blocking |
| F21. Clone-equivalence tests bypass the affected node's health calculation | New, blocking |
| F22. The runner lock is scoped to a queue directory | New, blocking |
| F23. Interrupted commands can overlap their retries | New, blocking |
| F24. Distinct queued executions can resolve the same recorded failure | New, blocking |
| F25. Release history accepts clone-local revision names | New, blocking |
| F26. Ledger validation accepts malformed content | New, blocking |

## Blocking findings

### F20. Autodev cannot stop its runner on normal lane completion

`tools/autodev.sh:144–150`, `tests/os/test_queue.py:241–257`

The final unqualified `wait` waits for every background child, including the indefinitely polling queue runner. The `EXIT` trap that stops that runner cannot execute until `wait` returns.

**Failing scenario.** Start autodev with `.imce-stop` already present. Every lane returns normally. The runner remains alive, the parent remains in `wait`, and the runner lock remains held. The same happens when every lane finishes after the release gate passes.

The regression extracts two shell functions, explicitly calls `stop_runner`, and checks for the textual presence of the trap. It bypasses the failing control flow. Consequently, the recorded passing test does not establish the final assertion of `CLM-OS-REFUSALS`.

**Fix.** Save the lane PIDs and wait specifically for those children. Let the exit trap terminate and reap the runner. Exercise the actual script with a stopped fixture and a bounded timeout, then verify both parent termination and lock availability.

### F21. Clone-equivalence tests bypass the affected node's health calculation

`tests/os/test_history.py:71–95,123–140`, `tests/os/test_imce_os.py:182–215`, `tools/imce_os/ops.py:1215–1218,1650–1658`

The fixture glues `CTX-CORE` but never glues `CTX-TIME`, the node whose legacy review uses the unreachable commit. `deliver` leaves that node active.

For an active node, `context_health` returns immediately without examining its review. `ready_contexts` offers a resume action regardless of whether that review reconstructs.

**Failing scenario.** Introduce a regression that makes glued-node health depend on the presence of the unreachable object while leaving `acceptance_problems` correct. Both clone comparisons still pass. The separate review assertions exercise acceptance reconstruction, but neither comparison exercises the reported production failure in glued-node health and scheduling.

**Fix.** Construct a genuinely glued legacy `CTX-TIME` before the squash, with consistent historical manifest and evidence snapshots. Assert the expected unhealthy and re-verification state without the ledger, and the expected healthy state and absence of re-verification with it, in both repositories. Include a downstream consumer to exercise propagation.

### F22. The runner lock is scoped to a queue directory

`tools/imce_os/queue.py:62–78,354–366`, `tests/os/test_queue.py:68–96`

The default queue directory is derived from the Git common directory. An explicit `IMCE_QUEUE_DIR` replaces that location entirely. The runner lock lives inside the selected directory.

**Failing scenario.** Two working clones on this machine, or two sessions configured with different queue directories, each start a runner. Both obtain their respective locks and can run memory-intensive builds simultaneously. The test only starts competing runners against the same directory.

This falls short of the lead's explicit one-runner-per-machine requirement and the corresponding documentation in `docs/OS.md:369–378`.

**Fix.** Use a shared machine-level execution lock independent of repository identity and queue storage selection. Add a regression using distinct queue directories that proves simultaneous execution is refused or serialized.

### F23. Interrupted commands can overlap their retries

`tools/imce_os/queue.py:271–282,319–324,359–384`, `tests/os/test_queue.py:127–148`

The runner owns the lock, while commands execute in separate sessions. A hard termination of the runner releases its lock without terminating its child. Even during orderly shutdown, `_stop_child` waits for the immediate child, which can exit while descendants remain alive.

**Failing scenario.** Kill the runner while a command is executing and leave the machine running. A replacement runner acquires the lock and retries the same request in the same worktree while the previous command is still executing. The two attempts can modify the same build directory and output.

The interruption test sends only `SIGTERM`. Its assertion that `count` still contains one line does not establish that the sleeping original process stopped. That process writes its line before sleeping and never writes another one.

**Fix.** Keep execution ownership until all command processes have terminated, including after unexpected runner death. Use process supervision or an equivalent recoverable execution lock. Test abrupt runner termination with a command that exposes continuing activity and assert that attempts never overlap.

### F24. Distinct queued executions can resolve the same recorded failure

`tools/imce_os/queue.py:201–205,298,317–327`, `tools/imce_os/ops.py:1167–1170`, `tests/os/test_queue.py:115–123`

The runner launches each submitted command in a fresh shell, but records the command list by joining its elements with ` && `. This discards the shell boundaries that determine execution behavior.

**Failing scenario.** Submit these two commands separately in a fixture containing `core/api.json`:

```sh
cd core
test -f api.json
```

The second command starts in the worktree root and fails. Submit the following as one command on unchanged content and configuration:

```sh
cd core && test -f api.json
```

It passes. Both requests record exactly the same command string. The passing record can therefore resolve the first failure through the ordinary command-equality check, despite executing a different command sequence.

**Fix.** Preserve command boundaries in the evidence command identity using an unambiguous representation, or execute exactly the shell expression recorded. Add a regression proving that the two executions cannot silently discharge each other's failures.

### F25. Release history accepts clone-local revision names

`tools/imce_os/ops.py:1454–1468,1530–1533`, `tools/imce_os/model.py:1213–1215`, `docs/OS.md:115–121`

The new reachability restriction protects the history helpers, but `history_covered` still passes the evidence commit directly to Git revision parsing. Evidence validation checks only that this field is present.

**Failing scenario.** A current-tree release receipt names a local branch pointing at HEAD. The original repository resolves that branch, finds no later commits and accepts the receipt's history. A single-branch clone lacking the local branch rejects it. A receipt naming `HEAD` also bypasses the documented full-ID requirement.

This contradicts the newly stated rule covering `cover`, `status` and `next`.

**Fix.** Require a full reachable commit object ID before the release-history calculation. Apply the same restriction consistently to historical reads. Add paired-repository regressions for a local-only branch name, an abbreviated ID and a valid full ancestor ID.

### F26. Ledger validation accepts malformed content

`tools/imce_os/history.py:182–189,201–210,226–235`, `tests/os/test_history.py:168–198`

The reader uses `None` for both an absent ledger and a successfully parsed JSON `null`. The validator treats both as absence. It also uses regex `match` with `$`, which accepts a terminal newline after the required hexadecimal characters.

**Failing scenario.** Replace the ledger's contents with valid JSON `null`. `ledger_problems` returns no format problems, and the ledger is silently interpreted as empty. A digest consisting of 64 lowercase hexadecimal characters followed by an escaped newline likewise passes the declared format check.

The committed test covers several malformed forms but misses these cases.

**Fix.** Distinguish an absent file from a present JSON null value, require a present ledger to be a regular JSON object, and use `fullmatch` for commit IDs and digests. Add negative fixtures for these cases.

## Evidence integrity

I checked the committed source hashes, tested-input hashes and supporting claim specifications against the current repository.

| Evidence | Tested paths | Assessment |
|---|---:|---|
| EVD-OS-TESTS-83 | 26 | Match |
| EVD-OS-VALIDATE-82 | 21 | Match |
| EVD-OS-CI-11 | 1 | Match |

The recorded suite contains all 287 previous test identities and 18 additions. It reports 305 passing tests in 77.161 seconds. No existing OS test was weakened or removed.

The validation record predates the final expansion of `CLM-OS-REFUSALS`, explaining its different subject. Its own supported claim specification and tested inputs remain current.

I independently inspected the historical `docs/OS.md` object at `56171562274e76519930be6c0fb5b8a4a3ad3879`. It is a non-executable regular file outside HEAD's ancestry. Its SHA-256 matches the sole committed ledger entry exactly. The diagnosis in `research/runs/CTX-OS.jsonl` identifies the affected review and its downstream consumers.

## Acceptance

| Item | Assessment |
|---|---|
| A1 | Recorded validation passed. All 33 baseline modules have context assignments. The new ledger format check has the gap in F26. |
| A2 | The recorded suite passed, including the existing refusal cases. The expanded claim is unsupported in the respects identified in F20–F25. |
| A3 | Pass. The unchanged CI workflow retains the required triggers and checks. Its retained successful evidence matches the current workflow and claim specification. |

## Scope and previous findings

I reviewed the committed range `c85236419ede..9fa541487e0c` and its commit messages, distinguishing the repair from incoming main-branch work.

The repair-specific diff against `3dc55cd` stays within CTX-OS outputs and its research records. The remaining changes in the requested range come from integrated work on other nodes and generated status updates.

The binding-rules section and the other declared export remain unchanged. I found no regression in F1–F18, no pre-existing OS test weakened, and no layer or engine-invariant violation attributable to this repair.

## Non-blocking observations

**F19 remains open.** `tests/os/test_imce_os.py:2620` and `research/runs/CTX-OS.jsonl:49` report 88 contexts. There are 89 matching context manifests, including at the historical reservation commit. Correct the comment and append a clarification if correcting the historical record.

The recorded suite retains two temporary-directory cleanup warnings without test failures.

CTX-OS remains active with stale seals pending completion of re-verification. That lifecycle state is expected at this review stage.

I performed an independent read-only review of the committed changes and records. I did not build the project, run CTest or rerun the OS test suite.

VERDICT: return
