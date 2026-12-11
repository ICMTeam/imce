SUBJECT: b8631dbd4a2724e01fc8bd383af1935e5a16429d9494061d346cf7729257fb6f

Reviewer: codex (codex exec --sandbox read-only, reasoning effort high; it wrote none of the node). Local paths are shortened to <repo> and <home>.

**Previous findings.** Item 1 is fixed for the reported change to a claim statement. Item 4 is fixed for overwriting an existing report. Item 6 is fixed for counting invocations and completing a successful retry. Items 2, 3 and 5 remain partly open.

**Claims.** `CLM-OS-VALID` and `CLM-OS-CI` hold. Validation exited 0, all 27 baseline modules have a context owner, and both recorded CI runs completed the four required checks. `EVD-OS-TESTS-54` records 199 passing tests, including the five refusals in A2. The broader `CLM-OS-REFUSALS` does not hold as stated. All three cited records match their source hashes, tested-input hashes and claim specifications.

**BLOCKING**

1. **A passing result can acquire different prerequisites after the run.** At `tools/imce_os/ops.py:216`, the begin digest omits the supported context’s prerequisite manifests. The recorder takes them at `tools/imce_os/ops.py:330`. In memory, I took the begin digest for `CLM-BUILD-NOTICE` while its prerequisite `CTX-OS` was active. Removing that prerequisite left the digest unchanged. `evidence add --dry-run` accepted the old pass with `context_inputs: {}`. Bind the supported context and its prerequisite IDs and manifest hashes at begin, check their soundness for a pass, and compare them at recording.

2. **The bookkeeping rule still allows a seal to adopt changed content.** At `tools/imce_os/model.py:845`, validation checks the spelling of the input path. With a directory link `research/current-claims` pointing to `research/claims`, validation accepted `research/current-claims/CLM-OS-CI.yaml`. A result tested on the parent link retained the same hash after the target claim changed. Sealing then accepted the file’s new hash at `tools/imce_os/ops.py:547`. I also reproduced the original direct-path case. `validate` now diagnoses it, but recording discounts the pre-existing error at `tools/imce_os/ops.py:348`, and `claim seal` proceeds. Apply the bookkeeping check to the declared path and its resolved route through parent directories. Enforce it when recording and sealing. Add a regression that changes the target between the result and the seal.

3. **Malformed claim inputs can pass validation or crash it.** At `tools/imce_os/model.py:844`, a YAML scalar `inputs: research/claims/CLM-OS-CI.yaml` is iterated one character at a time. I verified that validation reports no problem. With `inputs: 7`, it raises `TypeError`. Check that `inputs` is a list of normal-form path strings before iterating, and return a validation error for either scalar.

4. **The runner still publishes reports the recorder refuses.** At `tools/imce_os/review.py:88`, a valid first subject followed by `  Subject: previous round` passes the runner and fails the recorder’s duplicate check at `tools/imce_os/ops.py:337`. An indented `VERDICT: return` followed by a final `VERDICT: accept` also passes the runner, while `tools/imce_os/model.py:587` counts both. I confirmed both mismatches. A whitespace-only opening line also lets `_finish` insert the reviewer before the subject. Share the subject and verdict checks with the recorder and validate the **finished report** immediately before publication.

5. **The watchdog can report success without observing an event.** At `tools/imce_os/review.py:64`, stderr goes into the file used to measure JSON event progress. Diagnostics alone can satisfy the start deadline and keep resetting the idle deadline. At `tools/imce_os/review.py:112`, an exited process also succeeds without a final event check. An exit-zero process that writes a valid report and emits no event is accepted. Keep stderr separate, measure progress from the invocation’s JSON events, and require an observed event before accepting the report.

6. **The watchdog test misses both deadlines it purports to exercise.** The fake writes stderr before entering `silent` at `tests/os/test_review.py:33`. The recorded log at `research/evidence/files/CTX-OS/os-tests-54.txt:196` shows that both `silent,ok` and `stalls,ok` took the *idle* timeout. Moreover, the ten-second assertion at `tests/os/test_review.py:92` permits the five-second total timeout to trigger either retry. Removing both start and idle checks would still pass this test. Assert a start timeout for `silent`, an idle timeout for `stalls`, and refusal of a successful exit with no event. Retain the invocation-count and successful-retry assertions.

**NON-BLOCKING**

Two concurrent reviews at the same HEAD can select the same free filename at `tools/imce_os/cli.py:205`. Exclusive creation protects the first report, but the second reviewer loses its completed report to an uncaught `FileExistsError` at `tools/imce_os/review.py:78`. Retrying publication under the next free default name would preserve both.

I reviewed `edba709..bfb03c4`, used the recorded full-suite result, and ran validation and read-only probes. The delta stays within CTX-OS outputs and records and touches no engine layer. No files were modified.

VERDICT: return