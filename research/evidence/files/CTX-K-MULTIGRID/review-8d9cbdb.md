SUBJECT: 8a8643f09a97f6b7819b70bcf791d659f87161efd46b7d9c7fafccb26f3f1e4c

Reviewer: codex (codex exec --sandbox read-only, reasoning effort medium; it wrote none of the node). Local paths are shortened to <repo> and <home>.

## Findings ledger

| Previous finding | State | Assessment |
|---|---|---|
| 1. Solve report invalidates vectors | Fixed | Both solves check report and residual-storage overlap before resetting the report. |
| 2. Writable hierarchy through outputs | Fixed | Both solves and the preconditioner check hierarchy storage. Direct mutation is explicitly prohibited. |
| 3. CG eligibility | Fixed | The documentation gives sufficient positive-definiteness conditions and qualifies the Jacobi weight. |
| 4. Strength formulas and coarsening tests | Fixed | The claim includes the missing conditions. New fixtures exercise actual coarsening, equality, unequal diagonals and stored zeros. |
| 5. Residual-history accuracy | Fixed | Each history entry is checked against a long-double residual from a truncated solve, with the revised rounding bound. |
| 6. Independent mesh measurements | Open | Residuals, factors and complexity counts are independently recomputed, but the standalone stopping checks still trust the solver's threshold. |
| 7. Bit-identical solves | Open | Solution vectors are compared, but several report fields remain unchecked. |
| 8. Complete cycle operation | Fixed | The recursive reference uses requested options and distinguishes multilevel corrections. Level counts and non-V full-multigrid visits are covered. |
| 9. Full-multigrid accuracy coverage | Fixed | The accuracy claim is restricted to double and returned entries must be finite. |
| 10. Complete refusal state | Open | The original operand omissions are repaired, but new refusal cases omit state comparisons or combine multiple calls before checking state. |

No additional blocking implementation defect identified in the incremental diff.

## Blocking findings

Paths below are relative to `kernels/algebra/multigrid/`. Claim references are to `research/claims/CLM-MULTIGRID-METHODS.yaml`.

### 6. The standalone mesh measurements still trust the stopping threshold

`tests/convergence_test.cc:234,260–276,359–379`, claim lines 91–110.

The double test computes the requested threshold independently at line 234, but compares the true residual against `r.threshold` at line 266. The float test also uses `r.threshold` for both the floor and stopping checks. Neither establishes that the reported threshold equals the requested one on these grids.

**Failing scenario.** A solver that inflates the threshold for large problems can stop with a true relative residual of \(10^{-4}\) after four cycles. Its average factor is \(0.1\), comfortably within every double factor bound. An accurate history and an inflated reported threshold satisfy the new checks despite missing the requested \(10^{-6}\) tolerance. The separate residual-history fixture does not exercise these large grids.

**Fix.** Compare the reported threshold with the independently calculated requested threshold on every measured solve. Use the independent threshold plus the stated rounding slack for the true-residual check. For float, calculate the threshold from the float-stored right-hand side and use that threshold for the floor check too.

### 7. The determinism test does not compare complete solve reports

`tests/amg_test.cc:458–475`, `include/imce/kernels/algebra/multigrid.h:292–307`, claim lines 60–62.

The ordinary solve comparison omits `outcome`. The full-multigrid comparison checks only the solution and the sole residual norm, omitting `outcome`, `cycles`, `threshold` and `visits`.

**Failing scenario.** Two successful full-multigrid calls can produce identical vectors and residuals while differing in a visit counter or the bit pattern of the NaN threshold. The determinism test passes despite the explicit claim of bit-identical reports.

**Fix.** Use a shared complete-report comparison after each pair of solves. Compare the outcome, cycle count, entire visits array, threshold bits, history length and every history entry's bits. Include the NaN threshold in the bitwise comparison.

### 10. Some refusal checks still omit state or combine calls

`tests/refusals_test.cc:496–527,573–581,586–596`, claim lines 88–91.

- `VectorsInTheReport` never checks `r.visits`. A refusal that increments `visits[0]` while preserving the other report fields passes.
- `VectorsInTheHierarchy` checks the hierarchy and input only after both `Apply()` and `Diagonal()`. A mutation by the first call that the second reverses escapes detection. This also fails the explicit per-call comparison claim.
- The invalid-cycle preconditioner factory refusal checks only the returned error. A write through the hierarchy's writable CSR values before returning `kInvalidArgument` escapes detection.

**Fix.** Snapshot and compare every report field in the report-overlap fixture, including the complete visits array. Check the hierarchy and actual vector operands immediately after each preconditioner refusal. Snapshot the hierarchy around the invalid-cycle factory call as well.

## Non-blocking observations

- `tests/refusals_test.cc:243–248` retains the old comment asserting coarsening on a fixture that stops at one level. The new discriminating coarsening test in `tests/amg_test.cc:314–349` supplies the missing coverage. Correct the old comment to describe option acceptance.
- The incremental changes are confined to the declared output and node records. I found no weakened existing assertion, layer violation or unsound prior-review record. The committed previous report matches its recorded SHA-256.
- The claim remains proposed with no cited passing test evidence. The brief identifies the outstanding test and integration evidence. I reviewed the committed changes and records without building the project or running tests, as requested.

VERDICT: return
