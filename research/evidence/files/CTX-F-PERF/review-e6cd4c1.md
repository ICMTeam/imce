SUBJECT: 82a0bdbe158944bfdfff8b8a7089f9af1f181fbcbc669bd1e5b104d1284e6963

Reviewer: codex (codex exec --sandbox read-only, reasoning effort high; it wrote none of the node). Local paths are shortened to <repo> and <home>.

## Blocking findings

Paths beginning with `src/` or `tests/` below are relative to `foundation/metering/profile/`.

1. **Per-thread attribution can merge different threads.** `src/profiler.cc:233,257–270,351`. A thread records a counter or opens a region and terminates. A subsequently created thread can receive the same `std::thread::id`, inherit its counters and even successfully close its region. The barrier test covers simultaneously living threads only. Use a thread-lifetime identifier that survives native ID reuse, and test sequentially created and joined workers against one profiler.

2. **The request peak loses earlier report readings.** `src/profiler.cc:460–484`. With scripted readings of 100 at construction, 400 at the first `Report()` and 120 at the second, the second report gives a peak of 120. The earlier reading of 400 was applied only to the returned copy. Also, sampling before acquiring the lock allows a report to include regions recorded after its supposed end reading. Sample under the recording lock and retain the request peaks across reports. Test both successive reports and concurrent recording.

3. **Memory reports erase the distinction between measurements and estimates.** `src/profiler.cc:122–127`. A probe returning `ByteAmount::Estimated(400)` produces exactly the same reported reading as `ByteAmount::Measured(400)`. This defeats the measurement distinction required by the metering input, explicitly documented in `foundation/metering/include/imce/foundation/metering/resources.h:7–10`. Preserve the source in the report or exclude estimated readings, and test a mixed probe.

4. **Atomic trace replacement can destroy the previous file.** `src/profiler.cc:637–655`. If `trace.json.partial` is a symbolic link to an existing `trace.json`, opening it with `"wb"` truncates the previous trace immediately. The rename can subsequently replace the destination with a self-referencing link and return success. Concurrent writers also share the same temporary file. Create the temporary file exclusively without following links, clean up only a file owned by that invocation, and test preservation of the old destination when the temporary name is occupied. Reject embedded NULs in paths, which otherwise defeat the suffix as well.

5. **The benchmark runner can silently discard a requested output.** `src/benchmark.cc:459–475`. `--out=x --trace=x` reports success but leaves only the trace. `--out=x.partial --trace=x` likewise consumes the result file during trace publication. Reject conflicting destination and temporary paths before running or writing, and test that neither requested output is silently lost.

6. **The result serializer can emit invalid JSON and read past its buffer.** `src/benchmark.cc:64–108,385–391`. Under a comma-decimal numeric locale, an ordinary median of 2.5 becomes `2,50`, invalidating the promised schema. Separately, a caller-supplied `SampleSummary` containing the finite, in-domain value `1e100` makes `snprintf` return a length greater than 64, which `append` then reads from the 64-byte buffer. The public serializer declares no restriction to summaries produced by `SummarizeSamples`. Use checked, locale-independent conversion and validate unsupported summary values. Test a non-dot locale and an oversized finite value. Validate UTF-8 in public string inputs too, since an isolated `0xff` currently passes straight into the JSON.

7. **Warm-up calls are timed despite the explicit claim.** `src/benchmark.cc:148–159`, `tests/benchmark_test.cc:210–230`. `Repeat` reads `clock.Now()` before and after each warm-up and discards the readings. The test only establishes that warm-up durations are absent from the sample vector. Skip the clock reads when `samples` is null and use a counting clock to verify that two warm-ups and three repetitions without profiling perform exactly six reads.

8. **The parser rejects documented valid counts.** `src/benchmark.cc:36–40`, `tests/benchmark_test.cc:65–67`. `--repetitions=00000001` is decimal digits representing an in-range count, but the seven-character limit rejects it. The tests explicitly establish that leading zeros are accepted. Parse with checked accumulation or remove leading zeros before applying the length limit. Cover both count options.

9. **Buffered output failures can be reported as success.** `src/benchmark.cc:120–125,421–428,452–479`. With a fully buffered stream backed by `/dev/full`, a short listing or suite summary can fit in the buffer, return OK, and fail only during flushing. The read-only-stream test covers immediate failures alone. Check the flush result before returning success in both modes and exercise a delayed write failure.

10. **The disabled-profiler test inspects the wrong instance.** `tests/profiler_test.cc:541–575`. The profiler receiving the calls is destroyed before the state comparison. A second, freshly constructed profiler supplies the allegedly unchanged report and trace. The test also checks only host probe calls. Keep the exercised profiler alive, stop allocation counting before inspecting its state, and assert zero calls to both probe methods.

11. **The capacity test does not establish full statistics as claimed.** `tests/profiler_test.cc:476–503`, `research/claims/CLM-PERF.yaml:43–44`. Every duration is zero, and the assertions for dropped events check two call counts and the number of counters. An implementation that loses all untraced durations or the dropped counter's value passes. Advance the manual clock inside dropped regions and assert the complete expected report, including parent self time and counter totals.

12. **File-output checks reuse production serialization as their oracle.** `tests/profiler_test.cc:792–795`, `tests/benchmark_test.cc:423–442`. The expected trace comes from `TraceJson()` and the expected result file from `BenchmarkResultsJson()`, the same serializers used by the writers. The suite trace assertion checks only a prefix, so a trace truncated immediately after that prefix passes. Supply independent expected file contents for these scripted cases, including all selected cases and their trace phases, as required by OS binding rule 2.

## Non-blocking observations

- The M0 family interpretation is reasonable against `docs/PLAN.md` §3.3 and the foundation capability groups. The 11 registered cases use independently derived numerical checks. The added input declarations and the benchmark target's placement are consistent with that scope.
- The CPU-only system probe coverage and scripted device arithmetic are appropriately bounded. They establish no live-device measurement result.
- `research/claims/CLM-PERF.yaml:68–72` remains proposed with no evidence attached. Recording results after content review is permitted. Before verification, both compiler baselines and the integration results covering `foundation` and `foundation/metering` remain necessary. Adding `benchmark` to `required_evidence` would prevent omission of that evidence type at glue.
- `tests/no_exceptions.cc:15–44` omits `RunBenchmark` despite the `UsesEveryFunction` name and CMake comment. The headers themselves are included.
- The default brief command exceeded 60,000 characters. Rerunning with `--limit 200000` produced the matching subject at HEAD `e6cd4c115545`.
- The committed diff stays within the declared outputs and node records. I found no weakened pre-existing test or layer violation. No build or test was run during this review.

VERDICT: return
