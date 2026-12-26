SUBJECT: 025cfdcad08b83d1dc5e1bbd861a311f54be9e4fe4547f1b52fb4cfe07e560ae

Reviewer: codex (codex exec --sandbox read-only, reasoning effort medium; it wrote none of the node). Local paths are shortened to <repo> and <home>.

## Findings ledger

| Previous finding | State | Assessment |
|---|---|---|
| 1. SVD completion | Fixed | Completion algorithm and regressions preserved. |
| 2. Mixed-scale Jacobi | Fixed | Scaled normalization and orthogonality checks preserved. |
| 3. Exactly singular LU | Fixed | Reciprocal-condition checks preserved. |
| 4a. LU accuracy specification | Fixed | Normative Frobenius bound unchanged. |
| 4b. LU growth regression | Fixed | Normwise assertion preserved. |
| 5. Infinite solutions | Fixed | Overflow regressions preserved. |
| 6. Empty pivoted QR | Fixed | Zero-row handling preserved. |
| 7. Dense refusal preservation | Fixed | Individual operand snapshots preserved. |
| 8. Provider Cholesky threshold | Fixed | Equality and adjacent-value regressions preserved. |
| 9. Least-squares parity | Fixed | Independent solution and residual checks preserved. |
| 10. General eigenvalue parity | Fixed | Nonfinite rejection and matching regressions preserved. |
| 11. Other provider bounds | Fixed | Numerical checks preserved. |
| 12. Condition-number description | Fixed | Matrix families and condition measure remain distinguished. |
| 13. LP64 preflight | Fixed | All four accessible output elements remain checked. |
| 14. Missing sparse diagonal | Fixed | Structural validation still precedes provider selection. |
| 15. SpMM common order | Fixed | Both singleton-layout regressions remain intact. |
| 16. Sparse refusal and convention checks | Fixed | Previous checks preserved. |
| 17. Host scaling allocation | Fixed | Checked allocation preserved. |
| 18. Mixed-scale singular-value accuracy | Fixed | Individual relative-error checks preserved for both routines. |
| 19. Wilkinson permutation | Fixed | Identity pivots and separate interchange expectations preserved. |
| N1. Nonfinite dense inputs | Open | Previous out-of-domain limitation remains. |
| N2. Sparse scalar domain | Open | Constant-cost scalar-domain refusals remain absent. |
| N3. ADR 0016 selection | Open | Separate cuSPARSE entry points remain disclosed. |
| N4. LP64 discovery | Open | LAPACK integer ABI discovery remains unconstrained. |
| N5. Francis iteration limit | Fixed | Corrected iteration limit preserved. |
| N6. CUDA handle lifetime | Open | Thread-local handles still lack destruction. |
| Large leading dimension | Open | Address reservation failure can still skip the regression. |
| Growth regression sensitivity | Fixed | Maximum-residual and Frobenius assertions both preserved. |
| 20. Componentwise LU assertion | **Fixed** | Every residual is now compared with its own row allowance. |

**New findings:** None.

## Blocking findings

None.

### Verification of finding 20

`foundation/linalg/factor/tests/factor_test.cc:1177–1199`

The new assertion at line 1196 correctly evaluates the componentwise inequality

\[
|b_i-(Ax)_i|\leq\gamma_{3n}
\sum_j\left(\sum_{k\leq\min(i,j)}
|L_{ik}||U_{kj}|\right)|x_j|.
\]

The test reconstructs the unit diagonal of \(L\) correctly, uses the appropriate triangular index limits, and evaluates the residual independently in long double from the original matrix and right-hand side. The identity-pivot assertions establish that this example requires no permutation of the residual.

The previous counterexample is now detected. Perturbing the first solution component by \(10^{-10}\) produces a first-row residual exceeding its approximately \(9\times10^{-15}\) allowance. A larger allowance in another row can no longer conceal that failure.

The Frobenius assertion at line 1177 and maximum-residual assertion at line 1199 remain intact. The revised comment accurately describes all three checks. No test was weakened.

## Non-blocking findings

The six previously open non-blocking findings remain unchanged.

- **N1. Dense nonfinite inputs.** `foundation/linalg/factor/src/dense_factor.cc:858–893,967–995,1042–1072` retains the out-of-domain pre-write validation limitation.
- **N2. Sparse scalar domain.** `foundation/sparse/cusparse/src/sparse_cusparse.cc:524–605` retains the missing scalar-domain refusals.
- **N3. Provider selection.** The separate cuSPARSE interface remains explicitly disclosed in `research/claims/CLM-FACTOR-CUSPARSE.yaml`.
- **N4. LP64 discovery.** `foundation/linalg/factor/CMakeLists.txt:51` leaves the LAPACK integer ABI unconstrained.
- **N6. CUDA resources.** `foundation/linalg/factor/src/factor_cusolver.cc:56` and `foundation/sparse/cusparse/src/sparse_cusparse.cc:181` retain thread-local handles without destruction.
- **Large leading dimension.** `foundation/linalg/factor/tests/factor_parity_test.cc:938–943` permits a skip if virtual address reservation fails.

## Review coverage and evidence

The generated brief matches the requested subject and HEAD `0522f3f0a049`. I reviewed the single incremental commit from `9defbce6d18c`, its message, all four changed paths, the associated LU implementation and reference helpers, the three acceptance items and proposed claims, and the previous review record.

| Acceptance | Incremental assessment |
|---|---|
| A1 — Dense routines and checked failure | The LU regression is strengthened. Existing routine and refusal coverage is preserved. |
| A2 — LAPACK and cuSOLVER parity | Provider implementation, bounds and parity tests are unchanged. |
| A3 — cuSPARSE and dependency declarations | Sparse implementation, parity tests and dependency declarations are unchanged. |

The committed review report's SHA-256 matches `EVD-FACTOR-REVIEW-4`. Its subject, reviewed commit, failing verdict and supported claims agree with the record and run log.

The changes stay within the declared output and the node's research records. I found no new layer, dependency or engine-invariant violation.

All three claims remain proposed. The brief identifies outstanding prerequisite freshness, integration results and passing node evidence. The implementer's reported order-27 passing run is not independently established by this incremental diff. Acceptance here concerns the reviewed change. Those lifecycle requirements remain outstanding before gluing.

I ran no project build or tests.

VERDICT: accept
