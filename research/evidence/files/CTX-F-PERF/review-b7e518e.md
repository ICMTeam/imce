SUBJECT: 23a70c4090af2f8e2438f95683dcf7fd2a53ed00dc2d5fa6eff435f7e5d22714

Reviewer: codex (codex exec --sandbox read-only, reasoning effort medium; it wrote none of the node). Local paths are shortened to <repo> and <home>.

## Findings ledger

| Previous finding | State | Assessment |
|---|---|---|
| 1. Thread attribution | Fixed | Thread-lifetime tokens and joined-worker coverage remain intact. |
| 2. Request peak | Fixed | Persistent peak and independent snapshot expectations remain intact. |
| 3. Estimated memory | Fixed | Exclusion and `kUnsupported` coverage remain intact. |
| 4. Atomic replacement | Fixed | Exclusive temporary creation and embedded-NUL rejection remain intact. |
| 5. Conflicting outputs | Fixed | All 14 refusal cases remain intact. |
| 6. Result serialization | Fixed | Corrections and independent expectations remain intact. |
| 7. Warm-up timing | Fixed | Untimed repetitions still bypass sample clock reads. |
| 8. Decimal counts | Fixed | Checked accumulation and leading-zero coverage remain intact. |
| 9. Buffered failures | Fixed | Flush and stream-error checks remain intact. |
| 10. Disabled profiler | Fixed | The exercised instance and both probe counters remain checked. |
| 11. Trace capacity | Fixed | Independent duration, self-time and counter expectations remain intact. |
| 12. File oracles | Fixed | Literal result and trace expectations remain intact. |
| 13. Filesystem errors | Fixed | Both link-loop regressions retain their `kIo` expectations. |
| 14. Unavailable-device trace | Fixed | Complete independent trace expectations remain intact. |
| 15. Host-memory failure coverage | Fixed | All-failing probe coverage and exact omission counts remain intact. |
| Probe lifetime | Fixed | `RacingProbe` outlives the profiler on the successful path. |
| Worker join before fatal assertion | Open | Unchanged, non-blocking failure-path observation. |
| Bounded snapshot wait | Open | Unchanged, non-blocking scheduling limitation. |
| Conservative lexical conflict rule | Open | Unchanged and documented, non-blocking. |
| Outstanding test, integration and baseline evidence | Fixed | All four test rounds and both compiler baselines are recorded. |

## New blocking findings

None.

## Benchmark successor

**EVD-PERF-BENCH-GCC-2 is a valid successor to EVD-PERF-BENCH-GCC-1** under `docs/OS.md` §2.

I checked both records against their raw logs. The failed run linked the intended executable, then encountered missing GLIBC and CXXABI symbol versions before any benchmark case ran.

The successor retains the clean build, compiler, release preset and benchmark target. It launches that target through `cmake -E env` in the compatible tool environment. The evidence type, supported claim, claim specification, prerequisite exports, configuration, tested paths and content digests agree. Both runs report the same remote input digest before and after execution.

The successor executed all 11 cases with their checks enabled and exited successfully. The original failure remains recorded, and `research/claims/CLM-PERF.yaml:81–89` identifies the successor and explains the command change. No benchmark check was bypassed or weakened.

## Non-blocking observations

- `research/evidence/EVD-PERF-BENCH-GCC-1.yaml:52–53` contains a generic measurement note describing five timed runs after one warm-up. No measurements occurred. The explicit failing verdict, raw log and retirement reason establish the actual outcome unambiguously. Future failure notes should describe the attempted configuration and failure. Preserve this immutable evidence record.
- `foundation/metering/profile/tests/profiler_test.cc:967–969` still places the fatal assertion before `probe.Join()`. Moving the join immediately before the assertion would protect the failure path.
- `foundation/metering/profile/tests/profiler_test.cc:937–938` retains the bounded wait discussed previously.
- `CLM-PERF` remains proposed, appropriately pending the current review and subsequent verification and sealing.

## Review scope and evidence

I reviewed `git diff b44d319..b7e518ee5214` and all nine commit messages. Changes are confined to the node's research records. Implementation, tests, acceptance text and claim statement are unchanged.

I verified the recorded SHA-256 digests of the previous review and all seven new run logs, their commit attribution, and their correspondence with the run log.

| Remote configuration | Full suite | Profile subset |
|---|---:|---:|
| Debug GCC 15 | 582/582 | 6/6 |
| Debug Clang 21 | 582/582 | 6/6 |
| Release GCC 15 | 582/582 | 6/6 |
| Release Clang 21 | 582/582 | 6/6 |

All four records explicitly cover `foundation`, `foundation/metering` and both node outputs. Both successful release benchmark records retain all 11 default-size cases, five repetitions, successful checks and minimum, median, MAD and maximum timings. The harness defaults establish one warm-up.

The unchanged tests and independent benchmark expectations continue to cover A1. I found no weakened test, unsupported baseline, scope violation, layer violation or engine-invariant violation.

The default brief exceeded 60,000 characters. Rerunning with `--limit 200000` confirmed the requested subject at HEAD `b7e518ee5214`.

I did not build the project or run tests.

VERDICT: accept
