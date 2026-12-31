SUBJECT: deca72d1d3ef8426392cf86848913791870f9b1ad718d14319348d2322106ecc

Reviewer: codex (codex exec --sandbox read-only, reasoning effort medium; it wrote none of the node). Local paths are shortened to <repo> and <home>.

## Findings ledger

| Previous finding | State | Assessment |
|---|---|---|
| 1. Thread attribution | Fixed | Thread-lifetime tokens and sequential joined-worker coverage address ID reuse. |
| 2. Request peak | Open | Peak retention and locking are corrected. Concurrent reporting remains untested. |
| 3. Estimated memory | Fixed | Estimates are excluded and identified by `kUnsupported`. |
| 4. Atomic replacement | Fixed | Exclusive creation protects occupied temporary names. Embedded NULs are rejected. |
| 5. Conflicting outputs | Open | The comparison still misses aliases of nonexistent destinations. |
| 6. Result serialization | Fixed | Locale-independent conversion, sufficient storage, finite-value validation and UTF-8 replacement address the reported defects. |
| 7. Warm-up timing | Fixed | Untimed repetitions bypass sample clock reads. The counting-clock test checks six reads. |
| 8. Decimal counts | Fixed | Checked accumulation accepts leading zeros for both options. |
| 9. Buffered failures | Fixed | Both output modes check flushing and stream errors. |
| 10. Disabled profiler | Fixed | The exercised instance and both probe counters are inspected. |
| 11. Trace capacity | Fixed | Nonzero dropped durations, self times and counter totals have independent expectations. |
| 12. File oracles | Fixed | Literal result contents and independently specified trace events replace production-derived expectations. |

## Blocking findings

Paths beginning with `src/`, `include/` or `tests/` are relative to `foundation/metering/profile/`.

### 2. Concurrent report sampling remains untested

`include/imce/foundation/metering/profile/profiler.h:13,30–35`, `src/profiler.cc:446–453`, `tests/profiler_test.cc:460–478,826–847`.

The implementation now samples under the recording lock. The header explicitly identifies this as a tested rule. The successive-report test is single-threaded, and `ConcurrentRecordingCountsExactly` calls `Report()` only after joining every worker.

Moving `TakeSample` back above the lock while retaining the persistent peak would pass both tests. A report could then include a region recorded after its end reading.

Add a coordinated concurrent regression test using a synchronized probe and a recording worker. Establish that the report's memory reading and recorded regions belong to the same serialized snapshot.

### 5. Conflicting destinations can still overwrite a requested result

`src/benchmark.cc:169–176,517–522`, `tests/benchmark_test.cc:635–658`, `research/claims/CLM-PERF.yaml:62–64`.

Consider a fresh working directory with no `x`, and arguments `--out=x --trace=./x`. On libstdc++, `weakly_canonical("x")` can return the relative path `x` when no prefix exists, while `weakly_canonical("./x")` resolves the existing `.` prefix to an absolute directory. The comparison misses the conflict. Both publications can succeed, leaving only the trace.

The new conflict table uses paths rooted in an existing temporary directory throughout. It misses this case.

Make both paths absolute before normalization. Compare the actual destination and temporary directory entries, accounting for the fact that rename replaces a final symlink. Add regressions for bare relative names against `./` and absolute aliases, including both `.partial` directions. Assert refusal before any case or output.

### 13. Filesystem errors are reported as allocation failures

`src/benchmark.cc:171–176,517–518,565–567`, `include/imce/foundation/metering/profile/benchmark.h:294–299`.

The new comparison uses throwing filesystem operations inside a catch-all that translates every standard exception to `kAllocation`.

For example, supply two distinct outputs with one under a directory containing a symlink loop. Path resolution fails with a filesystem error, and the suite reports an allocation failure despite the documented `kIo` contract.

Use the filesystem error-code overloads and propagate a meaningful `kIo` status, or catch `filesystem_error` separately. Add a two-output regression with an unresolvable parent.

### 14. The unavailable-device test does not establish an intact trace

`tests/profiler_test.cc:503–542`, `research/claims/CLM-PERF.yaml:41–44`.

The new test checks `trace_events == 2` but never reads `TraceJson()`. An implementation emitting two incorrect events, incorrect timestamps, or an invalid serialized trace specifically when device sampling fails would pass. The claim explicitly says the test shows that the trace remains intact.

Compare the complete trace against independently written expected text for region `a`, beginning at `0.000` and ending at `0.007` microseconds, with zero dropped events.

### 15. Existing host-memory failure coverage was removed

`tests/profiler_test.cc:480–501`, replacing the previous `UnavailableMemoryIsLeftOut` test at `e6cd4c1:tests/profiler_test.cc:443–458`.

The previous test supplied failing readings for both host and device throughout the request. Its replacement supplies successful host measurements and one estimate. No remaining enabled-profiler scripted test supplies a failed host reading.

An implementation that substitutes zero for failed host measurements while correctly excluding estimates and failed device measurements would now pass. The previous test would have caught it. This weakens existing coverage under OS binding rule 3.

Restore the all-failing scripted case alongside the estimate test, asserting absent host and device readings at request and region level, four omissions apiece and both failure codes.

## Non-blocking observations

- The declared numerical inputs match the benchmark implementations. Adding `CTX-F-IO` is justified by the locale fixture's direct use of `foundation/io/cmake/make_locales.cmake`. Requiring benchmark evidence is appropriate for A1.
- `tests/no_exceptions.cc` now exercises `RunBenchmark`. The prior review record matches its stored report digest and reviewed commit.
- The incremental diff stays within the declared outputs and node records. I found no layer or engine-invariant violation.
- `CLM-PERF` remains proposed. Passing test and benchmark evidence, including both compiler baselines and integration coverage explicitly naming `foundation` and `foundation/metering`, remains necessary before verification. Live-device measurement remains outside the recorded CPU scope.
- The default brief exceeded 60,000 characters. Rerunning with `--limit 200000` produced the requested subject at HEAD `f4b0f5944e02`.

I reviewed the committed incremental diff and commit messages without building the project or running tests.

VERDICT: return
