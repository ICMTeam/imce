SUBJECT: d0300355dcd002c85ec38778d8191ba3ba77f71a7d6c52d621e55a1583013bc8

Reviewer: codex (codex exec --sandbox read-only, reasoning effort medium; it wrote none of the node). Local paths are shortened to <repo> and <home>.

## Findings ledger

| Finding | State | Assessment |
|---|---|---|
| 1. CUDA compilation | Fixed | The previous repair remains intact. The new reduction captures its view by value. |
| 2. Stale correction | Fixed | Correction clearing remains in place. |
| 3. Solution overlapping report | Fixed | The refusal and regression remain intact. |
| 4. Existing CG agreement | Fixed | The explicit scaled norm reproduces the existing acceptance decision, including the rounding-boundary case. |
| 5. Benchmark C inputs | Fixed | All 4,608 replayed comparisons remain, now with the existing residual evaluator. |
| 6. Independent thresholds | Fixed | Independent threshold and residual bounds remain in place. |
| 7. Last iterates and convergence override | Fixed | All nine methods have independently derived first iterates. The later-cycle cases now check cycle counts. |
| 8. Exact-rational reference | Open | The exclusions and partial-sum checks address most of the finding. One claimed recurrence coefficient still escapes verification. |
| 9. Fixed right preconditioning | Fixed | The outcome-changing cases remain intact. |
| 10. Stated test conditions | Fixed | The earlier repairs remain intact. |
| 11. New — Scaled-norm refusal | Open | The new test skips the claimed bitwise comparison of the solution. |

## Blocking findings

Paths below are relative to `kernels/algebra/krylov/` unless otherwise indicated.

### 8. A1 — The exact-rational checker misses the updated BiCGSTAB(2) coefficient

`tests/references/breakdown_cases.py:14–21,242–251`, `research/claims/CLM-KRYLOV-METHODS.yaml:52–59`.

The script explicitly includes every `rho` in its exactness guarantee. At line 243 it computes `rho0 = -om * rho0` without checking the result. The subsequent checks cover `rho1`, the quotient and `beta`. They do not establish the numerator and denominator bounds for `rho0` itself.

The committed `sigma_j = 0` case demonstrates the gap. Its first `rho1` is 8 and its initial `alpha` is zero. An erroneous first `rho0` of \(-2^{20}\) would violate the claimed strict bound, yet the checked quotient would be \(-2^{-17}\), `beta` would remain zero, and `rho0` would immediately be overwritten. The subsequent recurrence and expected breakdown would be unchanged.

**Fix:** Call `exact(rho0)` immediately after line 243. This closes the remaining coefficient check without changing the recurrence or its expected results.

### 11. A1 — The scaled-norm device refusal does not verify preservation of x

`tests/refusals_test.cc:134–153,331–346`, `research/claims/CLM-KRYLOV-METHODS.yaml:69–75`.

`ScaledNormInDeviceMemory` supplies a device-labelled solution backed by host storage. `ExpectRefused` sets `readable` to false for this view, skipping both the snapshot and the bitwise comparison. The test makes no subsequent comparison through the owning host array.

A regression that overwrites the solution with zeros before returning `kMemoryAccess`, while leaving the report and application counter untouched, would pass this test. The claim explicitly requires preservation of the solution's bit patterns for this refusal.

**Fix:** Snapshot the solution portion of the host backing array before `ExpectRefused` and compare every element's bit pattern through the host view afterward, for both scalar types. Distinct initial values for the right-hand side and solution would also expose an accidental copy between them.

## Non-blocking observations

- The scaled evaluation matches the formula and summation order in `imex.h:500–521`. `existing_cg_test.cc:295–324,528–559` checks acceptance through the existing evaluator while retaining the independent long-double bounds.
- The one-iteration references in `breakdown_test.cc:483–527` agree with the respective recurrences. The original iteration-limit assertions remain.
- The revised rational reference appropriately excludes square-root norms, stopping targets and TFQMR's decimal quasi-minimization.
- The three new evidence records identify the superseded commit and subject. The previous review report's SHA-256 matches its record. Neither proposed claim cites superseded evidence.
- The incremental changes stay within the declared output and node records. I found no new layer violation, vendor dependency or production reference-data access.
- I ran the requested brief command and inspected the committed diff, commit message, tests and records. I ran no project build or ctest.

VERDICT: return
