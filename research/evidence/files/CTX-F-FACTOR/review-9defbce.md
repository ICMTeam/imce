SUBJECT: ff8b895684f8d82b3d784ccc014ffd2de5af0b1ea2159cafd201aabd017eacaa

Reviewer: codex (codex exec --sandbox read-only, reasoning effort medium; it wrote none of the node). Local paths are shortened to <repo> and <home>.

## Findings ledger

| Previous finding | State | Assessment |
|---|---|---|
| 1. SVD completion | Fixed | Completion algorithm and regressions remain intact. |
| 2. Mixed-scale Jacobi | Fixed | Scaled normalization and orthogonality regressions remain intact. |
| 3. Exactly singular LU | Fixed | Reciprocal-condition checks remain intact. |
| 4a. LU accuracy specification | Fixed | The normative Frobenius bound remains unchanged. |
| 4b. LU growth regression | Fixed | The normwise assertion remains correct. The newly restored supplementary check introduces finding 20 below. |
| 5. Infinite solutions | Fixed | The overflow regressions remain intact. |
| 6. Empty pivoted QR | Fixed | Zero-row handling remains intact. |
| 7. Dense refusal preservation | Fixed | Individual operand snapshots remain intact. |
| 8. Provider Cholesky threshold | Fixed | Equality and adjacent-value regressions remain intact. |
| 9. Least-squares parity | Fixed | Independent solution and residual checks remain intact. |
| 10. General eigenvalue parity | Fixed | Nonfinite rejection and matching regressions remain intact. |
| 11. Other provider bounds | Fixed | Numerical checks remain intact. |
| 12. Condition-number description | Fixed | The matrix families and condition measure remain distinguished. |
| 13. LP64 preflight | Fixed | All four accessible output elements remain checked. |
| 14. Missing sparse diagonal | Fixed | Structural validation still precedes provider selection. |
| 15. SpMM common order | Fixed | Explicit device allocation preserves the required raw strides. Both singleton-layout cases assert their relevant strides and exact results. |
| 16. Sparse refusal and convention checks | Fixed | Previous checks remain intact. |
| 17. Host scaling allocation | Fixed | Checked allocation remains intact. |
| 18. Mixed-scale singular-value accuracy | Fixed | Both routines retain individual relative-error checks. |
| 19. Wilkinson permutation | Fixed | The growth test asserts identity pivots. The separate interchange and underflow examples assert their expected first-pivot behavior. |
| N1. Nonfinite dense inputs | Open | Previous out-of-domain limitation remains. |
| N2. Sparse scalar domain | Open | Constant-cost scalar-domain refusals remain absent. |
| N3. ADR 0016 selection | Open | Separate cuSPARSE entry points remain disclosed. |
| N4. LP64 discovery | Open | LAPACK integer ABI discovery remains unconstrained. |
| N5. Francis iteration limit | Fixed | Corrected iteration limit remains intact. |
| N6. CUDA handle lifetime | Open | Thread-local handles still lack destruction. |
| Large leading dimension | Open | Address reservation failure can still skip the regression. |
| Growth regression sensitivity | Fixed | The previous maximum-residual assertion has been restored alongside the Frobenius assertion. |
| **New finding 20. Componentwise LU assertion** | **Open** | The restored assertion checks independent maxima while its new comment claims a componentwise check. |

## Blocking finding

### 20. The restored Wilkinson check does not establish the componentwise inequality it claims

`foundation/linalg/factor/tests/factor_test.cc:1157–1161,1183–1198`

The new comment explicitly states that the componentwise inequality

\[
|b-Ax|\leq\gamma_{3n}|L||U||x|
\]

is checked. The identity pivot assertions correctly establish that no permutation is needed for this example.

However, lines 1186 and 1196 independently maximize the residual and the permitted error. Line 1198 establishes only

\[
\max_i |b-Ax|_i \leq
\max_i \left(\gamma_{3n}|L||U||x|\right)_i.
\]

A large allowance in one row can conceal an excessive residual in another. This reinstates the discrepancy identified in review 2, finding 4b, in the supplementary assertion.

**Failing scenario.** For the order-27 double example, perturb the returned first solution component by \(10^{-10}\). The first residual is then approximately \(10^{-10}\), while its individual allowance is approximately \(9\times10^{-15}\). The maximum row allowance is approximately \(1.21\times10^{-6}\). Both the restored maximum-residual check and the existing Frobenius check accept this perturbation.

The normative Frobenius claim remains correctly tested. The defect is the additional test's explicit claim of componentwise coverage.

**Fix.** Compare each residual with its corresponding allowance inside the outer loop, after computing `row`.

```cpp
EXPECT_LE(std::abs(b0(i, 0) - ax(i, 0)), gamma * row)
    << "row=" << i;
```

Retain the existing maximum-residual and Frobenius assertions. Alternatively, if only the previous maximum-residual sensitivity is intended, describe the supplementary assertion accurately as an infinity-norm consequence of the componentwise bound and remove the statement that the componentwise inequality itself is checked.

## Non-blocking findings

The previously open non-blocking findings remain unchanged.

- **Dense nonfinite inputs.** `foundation/linalg/factor/src/dense_factor.cc:858–893,967–995,1042–1072` retains the out-of-domain pre-write validation limitation.
- **Sparse scalar domain.** `foundation/sparse/cusparse/src/sparse_cusparse.cc:524–605` retains the missing scalar-domain refusals.
- **Provider selection and discovery.** The separate cuSPARSE interface remains disclosed. `foundation/linalg/factor/CMakeLists.txt:51` still leaves the LAPACK integer ABI unconstrained.
- **CUDA resources.** `foundation/linalg/factor/src/factor_cusolver.cc:56` and `foundation/sparse/cusparse/src/sparse_cusparse.cc:181` retain thread-local handles without destruction.
- **Large leading dimension.** `foundation/linalg/factor/tests/factor_parity_test.cc:938–943` still permits a skip if virtual address reservation fails.

## Review coverage

The generated brief matches the requested subject and HEAD `9defbce6d18c`. I reviewed the single incremental commit, all five changed paths, the associated implementation and test helpers, the three acceptance items and proposed claims, and the previous review record.

The SpMM correction reaches the intended descriptor cases. The 2×1 device B retains strides `(1,1)` and requires column-major `ldb = 2`. The 1×3 B and 2×3 C retain strides `(1,1)` and `(3,1)` respectively, requiring row-major `ldb = 3`. Both exact product expectations are independently correct.

The Wilkinson identity pivots agree with the implementation's first-candidate tie handling. The separate 2×2 examples exercise their stated pivot behavior. The previous maximum-residual sensitivity is preserved.

The committed review report's SHA-256 matches `EVD-FACTOR-REVIEW-3`. Its subject, reviewed commit, failing verdict and supported claims agree with the record and run log.

The changes stay within the declared outputs and the node's research records. I found no new layer or engine-invariant violation.

All three claims remain proposed. The brief identifies outstanding prerequisite freshness, integration results and passing node evidence. The reported RTX 3060 result is not independently established by the committed evidence in this incremental diff. I have not treated those pending lifecycle steps as grounds for return.

I ran no project build or tests.

VERDICT: return
