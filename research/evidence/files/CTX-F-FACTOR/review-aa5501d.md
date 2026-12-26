SUBJECT: 0543efe482556f03e88909a01f88f6a4ffd3fd52e9458682bd7bd6d651532271

Reviewer: codex (codex exec --sandbox read-only, reasoning effort medium; it wrote none of the node). Local paths are shortened to <repo> and <home>.

## Findings ledger

| Previous finding | State | Assessment |
|---|---|---|
| 1. SVD completion | Fixed | Completion algorithm and regression preserved. |
| 2. Mixed-scale Jacobi | Fixed | Scaled normalization and cutoff preserved. |
| 3. Exactly singular LU | Fixed | Reciprocal-condition checks unchanged. |
| 4a. LU accuracy specification | Fixed | Frobenius bound preserved. |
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
| 14. Missing sparse diagonal | Fixed | Structural validation unchanged. |
| 15. SpMM common order | Fixed | Both singleton-layout regressions preserved. |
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
| 21. Subnormal-column zeroing regression | Open, blocking | Exact equality is now asserted, but the output already contains zero before each call. The regression cannot establish that either routine writes the required zero. |

No additional blocking finding identified.

## Blocking finding

### 21. The exact-zero regression accepts an unwritten output

- `foundation/linalg/factor/tests/factor_test.cc:1385–1395`
- `foundation/linalg/factor/tests/factor_test_support.h:304–309`
- `research/claims/CLM-FACTOR-ROUTINES.yaml:45–48`

The new nested loops correctly exercise both routines, both matrix orientations and both precisions. They require successful completion and compare the smallest singular value exactly against zero.

However, the implementer's description that the outputs are pre-filled with 1 is incorrect. The test constructs the output with

```cpp
Vec<T> s(3, 1);
```

The constructor is declared as

```cpp
explicit Vec(index_t n, index_t inc = 1, T fill = T{})
```

The second argument specifies the stride. The omitted third argument initializes every element to zero.

**Failing scenario.** Consider a defect in the singular-value output transfer that copies only nonzero singular values, leaving the caller's corresponding element untouched when the computed singular value is zero. Both routines can return success, and the computed vectors can remain correct.

The new `EXPECT_EQ(s[2], T{0})` passes because `s[2]` was already zero. The existing `CheckSvd` calls also initialize their singular-value outputs to zero at `factor_test.cc:615,633`. Their reconstruction, orthogonality and closed-form comparisons consequently remain satisfied for this matrix.

A caller supplying an output vector containing ones would instead receive a smallest singular value of one, contradicting the revised claim.

The reported mutation demonstrates sensitivity to retaining a nonzero singular value. It does not establish sensitivity to omitting the required output write.

**Fix.** At `factor_test.cc:1388`, supply the fill argument explicitly.

```cpp
Vec<T> s(3, 1, T{1});
```

Preserve the exact equality, successful-status assertions, both loops and existing `CheckSvd` calls. A mutation that suppresses the write of the zero singular value should then fail the regression.

The current production implementation does write the value through `SvdImce` and `Scatter`. This finding concerns the strength of the regression.

## Acceptance and scope

| Acceptance | Incremental assessment |
|---|---|
| A1 — CLM-FACTOR-ROUTINES | Finding 21 remains a gap between the exact-zero claim and its regression. The independent closed-form reference, reconstruction and orthogonality checks remain intact. |
| A2 — CLM-FACTOR-PROVIDERS | Provider implementations, dispatch, parity bounds and tests unchanged. |
| A3 — CLM-FACTOR-CUSPARSE | Sparse implementation, parity tests and dependency entries unchanged. |

The only changed implementation-tree file is `foundation/linalg/factor/tests/factor_test.cc`, within the node's declared outputs. The other changes are the node's claim, previous review evidence, report and run log.

No existing test was weakened. No production code, dependency, layer rule or engine invariant changed.

## Non-blocking findings

The six previously open non-blocking findings remain unchanged.

- **N1. Dense nonfinite inputs.** `foundation/linalg/factor/src/dense_factor.cc:858–893,967–995,1042–1072`.
- **N2. Sparse scalar domain.** `foundation/sparse/cusparse/src/sparse_cusparse.cc:524–605`.
- **N3. Provider selection.** Separate cuSPARSE entry points remain disclosed in `CLM-FACTOR-CUSPARSE`.
- **N4. LP64 discovery.** `foundation/linalg/factor/CMakeLists.txt:51`.
- **N6. CUDA resources.** `foundation/linalg/factor/src/factor_cusolver.cc:56` and `foundation/sparse/cusparse/src/sparse_cusparse.cc:181`.
- **Large leading dimension.** `foundation/linalg/factor/tests/factor_parity_test.cc:938–943`.

## Evidence and review coverage

The generated brief matches the requested subject and HEAD `aa5501d8f11b`.

I reviewed the complete committed diff and commit message from `fcab6a1` through `aa5501d8f11b`, the SVD regression and its test helpers, the Jacobi cutoff, singular-value ordering and output transfer, the claim specifications and the previous review record.

The committed review 7 report has SHA-256 `5371c92a22f5514fd1eb1b02705f2410e434fc0158840648aa4ffa916dcb5295`, matching `EVD-FACTOR-REVIEW-7`. Its failed verdict, reviewed commit, subject and run-log entry agree.

The new test round remains outstanding as disclosed. The routines claim is proposed, and the brief identifies stale provider and sparse evidence and outstanding integration results. These are normal evidence-lifecycle requirements before gluing.

I ran no project build or tests.

VERDICT: return
