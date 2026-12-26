SUBJECT: 1670bd84a4dec73449b657224e3f038dc66f1e8d901d34fb1745086778edd793

Reviewer: codex (codex exec --sandbox read-only, reasoning effort medium; it wrote none of the node). Local paths are shortened to <repo> and <home>.

## Findings ledger

| Previous finding | State | Assessment |
|---|---|---|
| 1. SVD completion | Fixed | Completion algorithm and regression preserved. |
| 2. Mixed-scale Jacobi | Fixed | Scaled normalization and cutoff preserved. |
| 3. Exactly singular LU | Fixed | Reciprocal-condition checks preserved. |
| 4a. LU accuracy specification | Fixed | Frobenius bound unchanged. |
| 4b. LU growth regression | Fixed | Normwise assertion preserved. |
| 5. Infinite solutions | Fixed | Overflow regressions preserved. |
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
| 21. Subnormal-column zeroing regression | Fixed | Every output starts at one, so an omitted zero write now fails the exact comparison. |

No new blocking defect identified.

## Finding 21 verification

The change at `foundation/linalg/factor/tests/factor_test.cc:1388` implements the requested correction exactly.

```cpp
Vec<T> s(3, 1, T{1});
```

The constructor at `foundation/linalg/factor/tests/factor_test_support.h:304–309` uses its third argument to initialize the underlying storage. Consequently, `s[2]` contains one before every call.

The regression retains all eight combinations of precision, matrix orientation and routine. Each combination constructs a fresh output, requires successful completion and checks `EXPECT_EQ(s[2], T{0})`.

I traced the production path through the following locations.

- `factor_kernels.h:738–749` sets the subnormal column to zero.
- `dense_factor.cc:765–803` computes the column norms and orders the singular values.
- `dense_factor.cc:1499,1554` transfers the results of both routines through `Scatter`.
- `dense_factor.cc:282–293` writes every host output element.

Suppressing the zero write would leave `s[2]` equal to one and fail the regression. Retaining a nonzero singular value would also fail it. Both previously identified weaknesses are closed.

The independent long-double closed-form calculation, reconstruction, orthogonality and convergence checks remain intact.

## Acceptance and scope

| Acceptance | Incremental assessment |
|---|---|
| A1 — CLM-FACTOR-ROUTINES | The corrected regression covers the exact-zero claim. Existing numerical and refusal checks are preserved. |
| A2 — CLM-FACTOR-PROVIDERS | Provider implementations, dispatch, parity bounds and tests are unchanged. |
| A3 — CLM-FACTOR-CUSPARSE | Sparse implementation, parity tests and dependency entries are unchanged. |

The complete committed diff from `aa5501d8f11b` through `b3f92185b4a9` contains one test-line correction, the previous review report and evidence record, and two run-log entries.

The test lies within the node's declared outputs. No test was weakened. No production code, claim specification, dependency, layer rule or engine invariant changed.

## Non-blocking findings

The six previously open non-blocking findings remain unchanged.

- **N1. Dense nonfinite inputs.** `foundation/linalg/factor/src/dense_factor.cc:858–893,967–995,1042–1072`.
- **N2. Sparse scalar domain.** `foundation/sparse/cusparse/src/sparse_cusparse.cc:524–605`.
- **N3. Provider selection.** Separate cuSPARSE entry points remain disclosed in `CLM-FACTOR-CUSPARSE`.
- **N4. LP64 discovery.** `foundation/linalg/factor/CMakeLists.txt:51`.
- **N6. CUDA resources.** `foundation/linalg/factor/src/factor_cusolver.cc:56` and `foundation/sparse/cusparse/src/sparse_cusparse.cc:181`.
- **Large leading dimension.** `foundation/linalg/factor/tests/factor_parity_test.cc:938–943`.

One additional process observation concerns `research/runs/CTX-F-FACTOR.jsonl:25`. The implementer explicitly recorded continuing after two returns on finding 21, contrary to the two-return instruction in `.claude/skills/imce-dev/SKILL.md:280–281`. The deviation is disclosed, both failed reviews are preserved, and the underlying defect is now fixed. This does not constitute an unsound evidence record under the specified blocking bar.

## Evidence and review coverage

The generated brief matches the requested subject and HEAD `b3f92185b4a9`. Its parent is the previously reviewed commit `aa5501d8f11b`.

The committed review 8 report has SHA-256 `37b48b81fe325ea87be3d769f872241c91bfa7f4b8219813e2587791797e1a3c`, matching `EVD-FACTOR-REVIEW-8`. Its failed verdict, reviewed commit, subject and run-log entry agree.

The reported mutation outcome is consistent with the inspected code. I did not independently execute the mutation, build the project or run tests.

The fresh test round remains outstanding as disclosed. The routines claim is proposed, and the brief identifies stale provider and sparse evidence and outstanding integration results. These remain requirements before gluing.

VERDICT: accept
