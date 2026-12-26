SUBJECT: 8b64344bad406afd135c9173263aa4104522a331d37c2b6ef449a16f0a71a4ed

Reviewer: codex (codex exec --sandbox read-only, reasoning effort medium; it wrote none of the node). Local paths are shortened to <repo> and <home>.

## Findings ledger

| Previous finding | State | Assessment |
|---|---|---|
| 1. SVD completion | Fixed | Completion algorithm and regression preserved. |
| 2. Mixed-scale Jacobi | Fixed | Scaled normalization preserved. The new cutoff preserves the claimed mixed-scale case. |
| 3. Exactly singular LU | Fixed | Reciprocal-condition checks unchanged. |
| 4a. LU accuracy specification | Fixed | Normative Frobenius bound preserved. |
| 4b. LU growth regression | Fixed | Normwise assertion preserved. |
| 5. Infinite solutions | Fixed | Overflow regressions unchanged. |
| 6. Empty pivoted QR | Fixed | Zero-row handling unchanged. |
| 7. Dense refusal preservation | Fixed | Individual operand snapshots preserved. |
| 8. Provider Cholesky threshold | Fixed | Equality and adjacent-value regressions preserved. |
| 9. Least-squares parity | Fixed | Independent solution and residual checks preserved. |
| 10. General eigenvalue parity | Fixed | Nonfinite rejection and matching regressions preserved. |
| 11. Other provider bounds | Fixed | Numerical checks unchanged. |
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
| N3. ADR 0016 selection | Open | Separate cuSPARSE interface unchanged. |
| N4. LP64 discovery | Open | LAPACK integer ABI discovery remains unconstrained. |
| N5. Francis iteration limit | Fixed | Corrected iteration limit preserved. |
| N6. CUDA handle lifetime | Open | Thread-local handles still lack destruction. |
| Large leading dimension | Open | Address reservation failure can still skip the regression. |
| Growth regression sensitivity | Fixed | Maximum-residual and Frobenius assertions preserved. |
| 20. Componentwise LU assertion | Fixed | Each residual remains checked against its own row allowance. |

**New finding**

| Finding | State | Assessment |
|---|---|---|
| 21. Subnormal-column zeroing regression | Open, blocking | The regression checks convergence and normwise accuracy but cannot distinguish the newly specified zero singular value from a nonzero result. |

## Blocking finding

### 21. The new regression is weaker than the stated zeroing rule

- `foundation/linalg/factor/tests/factor_test.cc:608–638,1356–1382`
- `foundation/linalg/factor/include/imce/foundation/linalg/dense_factor.h:78–82`
- `research/claims/CLM-FACTOR-ROUTINES.yaml:45–48`

The revised accuracy contract explicitly specifies that an entirely subnormal rotated column is set to zero and its singular value is zero. The revised claim includes this behavior for the new regression matrix and its transpose.

`CheckSvd` compares every singular value against the independent closed form using the same absolute tolerance,

\[
20nu\,\sigma_{\max}=60u\,2^E.
\]

For the new matrix, the smallest exact singular value is approximately

\[
2^{-E}\frac{7\epsilon}{2}.
\]

The tolerance exceeds this value by many orders of magnitude in both precisions.

**Failing scenario.** A mutation that retains convergence and orthonormal completion but returns \(2^{-E}\epsilon\) instead of zero for the smallest singular value passes both singular-value comparisons. The corresponding change in reconstruction error is also far below the permitted bound. The same issue applies to `SingularValues`, which has no vector or reconstruction check.

The reported mutation against the original cycling kernel demonstrates sensitivity to nonconvergence. It does not establish sensitivity to the specified zero result.

**Fix.** Preserve the existing independent closed-form comparisons, reconstruction checks and orthogonality checks. Additionally require the smallest returned singular value to equal `T{0}` for both `Svd` and `SingularValues`, for both orientations of the new matrix and both precisions. The existing pattern at `factor_test.cc:1315–1332` provides a suitable way to inspect both routines separately.

This finding concerns the strength of the check. I found no defect in the implemented cutoff itself.

## Numerical assessment

### Backward stability of the cutoff

`foundation/linalg/factor/src/factor_kernels.h:705–753`  
`foundation/linalg/factor/src/dense_factor.cc:765–803`

The new cutoff is backward stable within the stated normwise accuracy requirement.

Let \(W\) be the initially scaled, nonzero matrix, with \(m\) rows and \(k\) columns, and let \(t\) be the smallest positive normal number of the working type. The scaling establishes

\[
\|W\|_F\geq \max_{ij}|W_{ij}|\geq \frac12.
\]

Discarding a column whose largest magnitude is below \(t\) introduces a perturbation with norm at most \(\sqrt m\,t\).

Once discarded, a column remains zero because subsequent pairs containing it are skipped. There are consequently at most \(k\) distinct nonzero columns discarded by this rule. Even using the conservative triangle inequality across successive rotations, the additional relative perturbation is bounded, apart from ordinary rotation rounding, by

\[
\frac{k\sqrt m\,t}{\|W\|_F}
\leq 2k\sqrt m\,t.
\]

For \(n=\max(m,k)\), its ratio to the \(20nu\) allowance is at most

\[
\frac{\sqrt n\,t}{10u}.
\]

Here \(t/u=2^{-102}\) for float and \(2^{-969}\) for double. The additional perturbation is negligible for representable matrix dimensions.

The power-of-two restoration preserves this relative-error argument. `SvdVectors` recognizes the zero column and delegates completion to `Complete`, preserving the existing orthonormal-completion mechanism.

### Preservation of the mixed-scale regression

`foundation/linalg/factor/tests/factor_test.cc:1299–1332`

The scaled small block in the existing regression is

\[
d_s
\begin{pmatrix}
1&1\\
0&1
\end{pmatrix},
\qquad d_s=2^{-2E-1}.
\]

Its smaller singular value is \(d_s/\varphi\). A two-element column with that norm has maximum magnitude at least \(d_s/(\sqrt2\varphi)\).

| Precision | Scaled input magnitude | Smallest normal | Lower bound after orthogonalization |
|---|---:|---:|---:|
| float | \(2^{-121}\) | \(2^{-126}\) | \(>2^{-123}\) |
| double | \(2^{-1001}\) | \(2^{-1022}\) | \(>2^{-1003}\) |

Both remain safely above the cutoff. The existing individual relative-error assertions continue to protect this case.

### New independent reference

`foundation/linalg/factor/tests/factor_test.cc:1356–1382`

For the small block \(M\), the reference correctly uses

\[
\operatorname{tr}(M^TM)=(1+g)^2+3,\qquad
|\det M|=g.
\]

Computing the smaller singular value through the determinant divided by the larger singular value avoids cancellation. The reference is independent of the Jacobi implementation and applies equally to the transpose.

The regression genuinely checks convergence, orthogonality, reconstruction and the documented normwise singular-value bounds. Finding 21 concerns the additional exact-zero behavior.

## Acceptance and scope

| Acceptance | Incremental assessment |
|---|---|
| A1 — CLM-FACTOR-ROUTINES | Cutoff is numerically justified. Finding 21 remains a gap between the revised claim and its regression. |
| A2 — CLM-FACTOR-PROVIDERS | Provider implementations, dispatch, parity bounds and tests unchanged. No new defect identified. |
| A3 — CLM-FACTOR-CUSPARSE | Sparse implementation, tests and dependency entries unchanged. No new defect identified. |

The production and test changes are confined to `foundation/linalg/factor`. The remaining changes concern research records, prerequisite re-verification and the merged geometry context and status changes. No new dependency, layer violation or engine-invariant violation was introduced.

No existing test was weakened.

## Non-blocking findings

The six previously open non-blocking findings remain unchanged.

- **N1. Dense nonfinite inputs.** `foundation/linalg/factor/src/dense_factor.cc:858–893,967–995,1042–1072`.
- **N2. Sparse scalar domain.** `foundation/sparse/cusparse/src/sparse_cusparse.cc:524–605`.
- **N3. Provider selection.** The separate cuSPARSE entry points remain disclosed in `CLM-FACTOR-CUSPARSE`.
- **N4. LP64 discovery.** `foundation/linalg/factor/CMakeLists.txt:51`.
- **N6. CUDA resources.** `foundation/linalg/factor/src/factor_cusolver.cc:56` and `foundation/sparse/cusparse/src/sparse_cusparse.cc:181`.
- **Large leading dimension.** `foundation/linalg/factor/tests/factor_parity_test.cc:938–943`.

## Evidence and review coverage

The generated brief matches the requested subject and HEAD `fcab6a1279ad`.

I reviewed the committed incremental diff and commit messages from `c11d05d` through `fcab6a1279ad`, the affected kernel and its caller, vector completion, regression helpers, claim specifications and relevant evidence records.

The committed review 6 report has SHA-256 `74c7d838636455226b4f5a0bf49baa99f04680ee0f1e317f52646d1131720ba1`, matching `EVD-FACTOR-REVIEW-6`.

The seven FACTOR round-one test records identify the previous subject and commit `960b867`. The subsequent CI failure is disclosed in the run log, the node is active again, and the revised routines claim is proposed with an empty evidence list. No `EVD-FACTOR-FMA-*` record is present at the reviewed HEAD. The historical passing results do not establish the revised claim or the new FMA configuration. Fresh results remain outstanding under the normal evidence lifecycle.

I ran no project build or tests.

VERDICT: return
