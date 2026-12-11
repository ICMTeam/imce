SUBJECT: 2a0b21483b564754bf8dca12d4cf1248507418f146d54aed9f5e2fa15f4d8652

Reviewer: codex (codex exec --sandbox read-only, reasoning effort high; it wrote none of the node). Local paths are shortened to <repo> and <home>.

I reviewed the CTX-OS delta from `7e0d798` to `edba709`. **CLM-OS-VALID and CLM-OS-CI hold. CLM-OS-REFUSALS is too strong as stated.** Validation exited 0, all 27 baseline modules have a context owner, and both recorded CI runs completed the four required checks. `EVD-OS-TESTS-53` records 195 passing tests, including the five refusals required by A2. The broader claim also promises refusal of evidence bound to another specification and of re-sealing after a change. Both have counterexamples.

All three cited records match their source hashes, current tested-input hashes and current claim specifications. None of the three claims has an unresolved recorded failure. The following findings concern what the changed checks permit.

**BLOCKING**

1. **A run can be recorded against a claim strengthened after it ran.** At `tools/imce_os/model.py:105`, excluding `research/claims` also removes the supported claim from `run begin --tested research`. `tools/imce_os/ops.py:308` takes its specification only at recording time. In a read-only, in-memory check, I strengthened the supported statement after taking the begin digest. The digest stayed equal and `add_evidence(..., dry_run=True)` accepted the old passing output with the new specification. Bind the supported claim IDs and their specification digests at `run begin` and compare them at recording. Unrelated claims can still be excluded.

2. **A parent directory can satisfy coverage for a claim file it omitted.** `tools/imce_os/ops.py:542` accepts a declared input when it lies beneath a tested path. A claim can declare another claim YAML as an input and cite a result tested on `research`. After that YAML changes, the parent hash still matches and sealing writes the file’s new hash. I confirmed this in memory with the seal write suppressed. Reject bookkeeping files as declared material inputs and use `depends_on` for claim dependencies, or require evidence that actually binds the declared file. Add a regression that changes the file between the result and the seal.

3. **The runner accepts a report the recorder refuses.** `tools/imce_os/review.py:119` accepts `SUBJECT: abc`. The success test at `tests/os/test_review.py:62` explicitly expects it. I checked the same report against the recorder’s parser at `tools/imce_os/ops.py:332`, which finds zero valid subjects. Share the recorder’s digest and duplicate-subject checks, apply them to the finished report, and use a valid 64-hex digest in the passing fixture. Keep `abc` as a refusal case.

4. **A repeat review can overwrite pinned evidence.** The default filename at `tools/imce_os/cli.py:206` depends only on the node and HEAD. `tools/imce_os/review.py:69` opens it for replacement. Running the command twice at the same commit, with the first report already recorded, can replace its bytes and invalidate that record’s SHA-256. Publish each report with exclusive creation and choose a fresh filename or refuse an occupied destination.

5. **The watchdog can monitor another review.** `tools/imce_os/review.py:85` selects the newest rollout anywhere in the shared sessions directory. With two reviews starting together, growth from one can keep the other’s stalled attempt alive until the total timeout. A completed process can also leave the loop at line 79 without any session having been observed. Bind progress to the launched invocation, for example through its own event stream and session ID. Test two simultaneous attempts and a successful process exit without the required session.

6. **The retry test passes if retries are removed.** `tests/os/test_review.py:70` checks for an exception, an upper time bound and an absent report. A single timeout satisfies all three. The recorded log also shows the second “stalls” attempt taking the *no-session* path because the fake reuses its rollout filename. Give each invocation a distinct session file, assert the invocation count, and include a first-attempt stall followed by a successful retry.

**NON-BLOCKING**

The whole-tree gate digest still includes claim bytes through `raw=True`. Review subjects still include the node’s claim specifications, seals still fingerprint cited evidence, and directly naming `research/claims` as `--tested` is refused. Dropping the REVIEW-46 citation preserved its record. The scoped changes leave the layer rules and engine invariants intact. I used the recorded suite output and read-only checks for this review. No files were modified.

VERDICT: return