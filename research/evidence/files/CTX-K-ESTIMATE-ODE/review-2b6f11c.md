SUBJECT: 44837faadf69987208fd5f9068b3f146a431e82118ad63f0a2e5e997848061f9

Reviewer: codex (codex exec --sandbox read-only, reasoning effort high; it wrote none of the node). Local paths are shortened to <repo> and <home>.

**Blocking findings**

1. `kernels/estimate/include/imce/kernels/estimate/step_doubling.h:480` — Premature underflow can produce a false zero. With `d = denorm_min()`, `p = 2` and `s = 3 × 2^52`, the exact estimate is `2^-1022`, but `d / 3` rounds to zero. Use range-safe scaling and add this regression.

2. `step_doubling.h:462–480` — The callback can modify the original request through a captured reference after validation. Setting `coarse_steps = INT64_MAX` during the first observation causes signed overflow on the second. Snapshot the request before validation and use that copy throughout. Add a regression.

3. `kernels/estimate/tests/reference_test.cc:378–385,499–505,530–537` — A1 derives the expected estimate from the estimator’s own difference. A2 selects both reference populations using the computed `e.clear`. Independently calculate the pointwise difference from the test observations and determine frozen eligibility from frozen differences and errors. Assert matching populations and claimed counts.

4. `reference_test.cc:515–523,619,635–637` — A2 claims calibrated re-estimation, but the test multiplies raw estimates itself. Line 619 repeats that multiplication. Call `EstimateStepDoubling` with each calibrated safety factor and use its returned estimate. Assert the 222 decisions, 30 unavailable pairs and per-request false-success and false-failure counts independently.

5. `kernels/estimate/tests/step_doubling_test.cc:202–205,336–342` — A3’s non-finite cases omit the empty `difference()` check. Failure tests check only the status code and preserved estimate. Check both optional values, the assessment reason and propagation of the callback’s diagnostics.

**Non-blocking**

The frozen data independently reproduce all reported statistics and both false failures. Reference digests, overlap, production dependencies and ordinary work accounting agree. The additional time and gate commits predate node activation. No existing test was weakened.

Name and justify numerical tolerances per CODING_STANDARD §3.11. Document workspace-view lifetimes and allocation-size overflow. The compiler matrix remains unverified pending evidence. No configuration, builds or tests were run.

VERDICT: return
