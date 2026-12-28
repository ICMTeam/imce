SUBJECT: 7ddee1cd1b10b526ff8a89aa0115cc83daecba8ce264f21eb7aea77e07eaa900

Reviewer: codex (codex exec --sandbox read-only, reasoning effort medium; it wrote none of the node). Local paths are shortened to <repo> and <home>.

## Findings ledger

| Finding | State | Assessment |
|---|---|---|
| 1. CUDA compilation | Fixed | The previous capture repair remains intact. |
| 2. Stale correction | Fixed | Correction clearing remains in place. |
| 3. Solution overlapping report | Fixed | The refusal and regression remain intact. |
| 4. Existing CG agreement | Fixed | The scaled evaluator and rounding-boundary comparison remain intact. |
| 5. Benchmark C inputs | Fixed | All 4,608 replayed comparisons remain. |
| 6. Independent thresholds | Fixed | Independent threshold and residual checks remain intact. |
| 7. Last iterates and convergence override | Fixed | The independent iterate references and cycle assertions remain intact. |
| 8. Exact-rational reference | Fixed | The updated `rho0` is checked immediately. Both gamma recurrences now check products and partial sums. |
| 9. Fixed right preconditioning | Fixed | The outcome-changing cases remain intact. |
| 10. Stated test conditions | Fixed | The earlier repairs remain intact. |
| 11. Scaled-norm refusal | Fixed | The test compares all eight backing elements bit for bit, including the signed zero, for both scalar types. |
| 12. New — Per-refusal preservation | Open | The expanded claim promises preservation for each refusal, but two calls share one comparison. |

## Blocking finding

### 12. A1 — The device-labelled vector checks can conceal a mutation

`kernels/algebra/krylov/tests/refusals_test.cc:319–331`, `research/claims/CLM-KRYLOV-METHODS.yaml:70–77`.

`VectorsInAnotherSpace` snapshots one backing array, uses it as `b` in the first refused call and as `x` in the second, then compares it only after both calls. The revised claim explicitly covers preservation of device-labelled `b` and `x` for each refusal.

A regression that changes a backing element from positive zero to negative zero during the first refusal and clears the device-labelled solution to positive zero during the second would pass both final comparisons. Neither refusal would satisfy the claimed preservation guarantee. The report and application counters could remain unchanged throughout.

**Fix:** Add `EXPECT_EQ(BitPatterns(memory.data(), kOrder), before);` immediately after line 327, before the second call. Retain the existing final comparisons. This establishes preservation independently for both refusals.

## Non-blocking observations

- `breakdown_cases.py:243–244,281–286` closes finding 8. The `summed()` helper checks every term and nonempty subset sum while the recurrence runs. The revised expressions preserve the signs and indices of `krylov.h:1523–1538`.
- `refusals_test.cc:346–366` closes finding 11. Distinct initial vectors expose accidental copying or clearing, and comparison through the owning host array avoids dereferencing device-labelled views.
- The previous review report's SHA-256 matches `EVD-KRYLOV-REVIEW-3`. Its commit, subject, failing verdict and supported claims agree with the recorded review.
- The incremental diff stays within the declared output and node records. No existing assertion was removed or loosened. No production code, layer dependency or engine invariant changed.
- Both claims remain proposed with empty evidence lists. Fresh passing results remain necessary before gluing. I inspected the brief, committed diff, commit message, relevant code, tests and records without building the project or running tests.

VERDICT: return
