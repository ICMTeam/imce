SUBJECT: 8465b078760cdcc68ac37dcb4a771d176316d899e02d3116a52999a429958d8e

Reviewer: codex (codex exec --sandbox read-only, reasoning effort medium; it wrote none of the node). Local paths are shortened to <repo> and <home>.

## Findings ledger

| Previous finding | State | Assessment |
|---|---|---|
| 1. SVD completion | Fixed | The checked completion algorithm and regressions remain intact. |
| 2. Mixed-scale Jacobi | Fixed | Singular vectors are normalized using scaled columns. The subnormal-column regression checks orthogonality in both precisions. |
| 3. Exactly singular LU | Fixed | The reciprocal-condition check and associated regressions remain intact. |
| 4a. LU accuracy specification | Fixed | The revised Frobenius bound accommodates row permutations and the previous underflow counterexample. |
| 4b. LU growth regression | Fixed | The helper evaluates the revised normwise inequality directly. A separate issue with the claimed permutation is identified below. |
| 5. Infinite solutions | Fixed | Both least-squares examples exceed the rank threshold and require the nonfinite-solution diagnostic. |
| 6. Empty pivoted QR | Fixed | The zero-row handling remains intact. |
| 7. Dense refusal preservation | Fixed | The individual operand snapshots remain intact. |
| 8. Provider Cholesky threshold | Fixed | The equality and adjacent-value regressions remain intact. |
| 9. Least-squares parity | Fixed | Independent solutions and residual checks remain intact. |
| 10. General eigenvalue parity | Fixed | The matcher rejects nonfinite components on either side. Direct duplicate and nonfinite regressions are present. |
| 11. Other provider bounds | Fixed | The previous numerical checks remain intact. |
| 12. Condition-number description | Fixed | The matrix families and condition measure remain distinguished. |
| 13. LP64 preflight | Fixed | The refusal test now also checks all four accessible output elements. |
| 14. Missing sparse diagonal | Fixed | Structural validation still precedes provider selection. |
| 15. SpMM common order | Open | Descriptor construction is corrected. The new single-column regression silently changes the input layout before the provider call. |
| 16. Sparse refusal and convention checks | Fixed | The previous refusal and convention checks remain intact. |
| 17. Host scaling allocation | Fixed | Checked allocation remains in place. |
| 18. Mixed-scale singular-value accuracy | Fixed | Both `Svd` and `SingularValues` are checked against each exact singular value's own magnitude. |
| N1. Nonfinite dense inputs | Open | The previous input-validation limitation remains outside the numerical domain. |
| N2. Sparse scalar domain | Open | Constant-cost scalar-domain checks remain absent. |
| N3. ADR 0016 selection | Open | Separate cuSPARSE entry points remain explicitly disclosed. |
| N4. LP64 discovery | Open | LAPACK discovery still leaves the integer ABI unconstrained. |
| N5. Francis iteration limit | Fixed | The corrected iteration limit remains intact. |
| N6. CUDA handle lifetime | Open | Both thread-local provider handles still lack destruction. |
| Previous unnumbered large-leading-dimension finding | Open | Output preservation is now checked. Address reservation failure can still skip the case. |
| New finding 19. Wilkinson permutation | Open | The order-27 regression claims a nontrivial row permutation, but its pivot sequence is the identity. |

## Blocking findings

### 15. The single-column SpMM regression loses the layout it claims to exercise

`foundation/sparse/cusparse/tests/cusparse_test.cc:370–376`  
`foundation/sparse/cusparse/tests/cusparse_test_support.h:293–298`  
`foundation/sparse/tests/sparse_test_support.h:244–250`  
`foundation/array/include/imce/foundation/array/layout.h:150–163`

The production fix correctly passes the common order to `DescribeDense` and computes `LeadingDimension` for B. The regression for the original failing case does not reach that case.

The new test requests a row-major 2×1 B through `RunMm(..., true)`. The host matrix has strides `(1,1)`. However, `RunMm` transfers it to the device using `Placed`, which first allocates a default column-major array and retains that allocation whenever `SameMapping` succeeds.

`SameMapping` ignores strides of dimensions with extent one. Consequently, the row-major source `(1,1)` and column-major destination `(1,2)` compare equal. The device B has strides `(1,2)` when `CusparseMm` receives it.

Restoring the previous raw-stride calculation for the column-major descriptor would therefore give `ldb = 2` in this regression, and the defective implementation would pass it. The original failing input requires a raw second stride of 1.

The separate 1×3 regression does exercise the intended row-major descriptor case.

**Fix:** Allocate the 2×1 device B explicitly with `LayoutRight{}`, copy the host data into that allocation, and assert both device strides immediately before calling `CusparseMm`. Retain the exact output check. This can be done inside the node's test directory without modifying the prerequisite's shared helper.

### 19. The Wilkinson growth test claims a permutation that never occurs

`foundation/linalg/factor/tests/factor_test.cc:1066–1083,1145–1166`  
`foundation/linalg/factor/src/factor_kernels.h:118–135`

The revised comment states that the order-27 double matrix is factored with a nontrivial row permutation. The test selects the IMCE implementation, whose partial pivoting retains the first candidate on equal magnitudes.

For the constructed Wilkinson matrix, every candidate in each of the first 26 pivot columns has magnitude one. Elimination changes the last column while preserving the ties in subsequent pivot columns. Consequently,

\[
p_k=k,\qquad k=0,\ldots,26.
\]

The growth is indeed \(2^{26}\), but no interchange occurs. The test also never asserts that an interchange happened.

The separate 2×2 regression does exercise pivoting, so the revised numerical claim's row-interchange coverage is present. The specific order-27 test description and the implementer's account of its coverage are nevertheless false.

**Fix:** Correct the order-27 description to state that the pivot permutation is the identity, and assert a nonidentity pivot in the separate row-interchange regression. If simultaneous growth and pivoting are intended, add a suitably row-permuted growth matrix, verify its actual growth and permutation, and retain the original growth case.

## Non-blocking findings

- **Growth regression sensitivity.** `foundation/linalg/factor/tests/factor_test.cc:1086–1109,1164–1166` replaces the previous maximum-residual assertion with the revised Frobenius assertion. The new check matches the new claim, but it does not preserve every failure detected by the previous assertion. For example, perturbing the order-27 double solution's penultimate component by \(1.5\times10^{-6}\) produces two residual entries of that magnitude. The previous allowance is approximately \(1.21\times10^{-6}\), while the new Frobenius allowance is approximately \(4.26\times10^{-6}\). Retain the previous assertion alongside the revised one to preserve regression sensitivity under `docs/OS.md` rule 3.
- **Dense nonfinite inputs.** `foundation/linalg/factor/src/dense_factor.cc:858–893,967–995,1042–1072` retains the previously identified pre-write validation limitation.
- **Sparse scalar domain.** `foundation/sparse/cusparse/src/sparse_cusparse.cc:524–605` retains the missing scalar-domain refusals.
- **Provider selection and discovery.** The separate cuSPARSE interface remains unchanged, and `foundation/linalg/factor/CMakeLists.txt:51` still does not constrain LAPACK discovery to LP64.
- **CUDA resources.** `foundation/linalg/factor/src/factor_cusolver.cc:56` and `foundation/sparse/cusparse/src/sparse_cusparse.cc:181` retain thread-local handles without destruction.
- **Large leading dimension.** `foundation/linalg/factor/tests/factor_parity_test.cc:938–943` still permits a skip if virtual address reservation fails. The current commit contains no recorded factor run establishing execution of that case.

## Review coverage

The generated brief matches the requested digest and HEAD `466a1bfac47a`. I reviewed the single incremental commit, its 17 changed paths, the revised claims, the previous review record and the dependency re-verification records.

The previous report's SHA-256 matches `EVD-FACTOR-REVIEW-2`. The four new dependency records bind the current dependency manifest digest. Both unsuccessful integration records explicitly report `imce.capabilities.manifest` as the failing test.

The implementation changes stay within the declared factor and cuSPARSE outputs. The additional records concern the prerequisite re-verification. I found no new layer or engine-invariant violation.

All three factor claims remain proposed. The brief identifies outstanding prerequisite freshness, integration results and passing node evidence. I have not treated those pending lifecycle steps as grounds for this verdict. I ran no project build or tests.

VERDICT: return
