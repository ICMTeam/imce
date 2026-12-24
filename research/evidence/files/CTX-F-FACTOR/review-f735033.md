SUBJECT: 3fd80fbc0d60296a993a294d9873fc9e61db4a5df092ace46adec30f02be705c

Reviewer: codex (codex exec --sandbox read-only, reasoning effort medium; it wrote none of the node). Local paths are shortened to <repo> and <home>.

## Findings ledger

| Previous finding | State | Assessment |
|---|---|---|
| 1. SVD completion | Fixed | Selects the best projection, checks its norm and propagates failure. Both requested regressions are present. |
| 2. Mixed-scale Jacobi | Open | Pairwise scaling fixes the original example. Normalization can still return a non-unit singular vector on in-domain data. |
| 3. Exactly singular LU | Fixed | The reciprocal-condition check catches the original counterexample. LU, determinant and inverse have regressions. |
| 4. LU growth and accuracy | Open | Both growth examples are addressed, but the revised componentwise claim is false and its regression checks a weaker bound. |
| 5. Infinite solutions | Open | The finite-result checks are implemented. The double least-squares regression exits through the rank check before solving. |
| 6. Empty pivoted QR | Fixed | The zero-row case avoids element addresses and initializes the permutation. |
| 7. Dense refusal preservation | Fixed | The rewritten tests snapshot operand storage and compare it immediately after individual calls. |
| 8. Provider Cholesky threshold | Fixed | The saved diagonal permits direct pivot evaluation. Equality and adjacent values are tested. |
| 9. Least-squares parity | Fixed | Independent long-double solutions and actual residuals are used for both shapes. The revised bound explicitly specifies \(20nu\). |
| 10. General eigenvalue parity | Open | Matching is bijective and the finite-value tolerance is correct. The matcher silently discards NaN distances. |
| 11. Other provider bounds | Fixed | Pivoted QR, symmetric residuals and determinants now have the requested checks. |
| 12. Condition-number description | Fixed | The claim distinguishes the matrix families and identifies the Frobenius condition measure. |
| 13. LP64 preflight | Fixed | Routing checks relevant extents and leading dimensions before factorization. Both requested examples are present. |
| 14. Missing sparse diagonal | Fixed | Structural validation precedes layout and provider selection. Separate valid triangular operands exercise availability. |
| 15. SpMM common order | Open | Common-order selection is corrected, but the input descriptor still uses an invalid leading dimension for some singleton layouts. |
| 16. Sparse refusal and convention checks | Fixed | The main refusal suite checks outputs individually. All three unavailable routines and the missing SpMM conventions are exercised. |
| 17. Host scaling allocation | Fixed | Checked host-buffer allocation replaces the throwing vector allocation. |
| N1. Nonfinite dense inputs | Open | Solve and reflector inputs remain incompletely checked. Outside the numerical domain. |
| N2. Sparse scalar domain | Open | The constant-cost scalar checks remain absent. Outside the numerical domain. |
| N3. ADR 0016 selection | Open | The separate cuSPARSE interface remains explicitly disclosed. |
| N4. LP64 discovery | Open | LAPACK discovery still leaves the integer ABI unconstrained. |
| N5. Francis iteration limit | Fixed | The comparison now uses `>= 30 * n`. |
| N6. CUDA handle lifetime | Open | Both thread-local handles still lack destruction. |

There is one additional blocking test gap concerning the claimed relative accuracy of the mixed-scale SVD regression.

## Blocking findings

Paths beginning with `factor/` are relative to `foundation/linalg/`. Paths beginning with `cusparse/` are relative to `foundation/sparse/`.

### A1 — Dense factorisations

**2. SVD normalization still loses orthogonality through underflow.**

`factor/src/factor_kernels.h:84–98,652–657`, `factor/src/dense_factor.cc:716–725,763–791`.

In float, let \(d=2^{-60}\), \(h=2^{-23}\), and use

\[
A=\begin{pmatrix}
2^{60}&0&0\\
0&d(1+h)&d\\
0&d&d(1+h)
\end{pmatrix}.
\]

Every nonzero input is within the specified domain. Global scaling makes the small block proportional to \(2^{-121}\). Its two columns have equal norms, so Jacobi applies a 45-degree rotation. With separately rounded float products, the resulting difference column has nonzero entries \(16q,-16q\), where \(q=2^{-149}\). The columns are orthogonal, so the convergence check succeeds.

`Norm2` rounds the difference column's norm to \(23q\). Dividing by that rounded subnormal gives a squared vector norm of \(512/529\), an orthogonality error of approximately 0.0321. The stated \(20nu\) tolerance is approximately \(3.58\times10^{-6}\).

Normalize from the column divided by its maximum magnitude, using the norm of that scaled column. Compute the singular value separately with appropriate exponent handling. Add this matrix and its transpose as regressions.

**4a. The revised componentwise LU claim omits the row permutation and underflow qualification.**

`research/claims/CLM-FACTOR-ROUTINES.yaml:23–26`, `factor/include/imce/foundation/linalg/dense_factor.h:60–75`, `factor/src/factor_kernels.h:150–175`.

The claim states

\[
|b-Ax|\leq\gamma_{3n}|L||U||x|.
\]

Take \(A=\left(\begin{smallmatrix}0&3\\1&0\end{smallmatrix}\right)\) and \(b=(1,0)^T\). Partial pivoting gives \(L=I\), \(U=\operatorname{diag}(1,3)\), and \(x=(0,\operatorname{fl}(1/3))^T\). The first component of the claimed bound is zero, while the first component of the exact residual is nonzero.

There is also an independent in-domain underflow counterexample even without pivoting. In float, take

\[
A=\begin{pmatrix}2^{60}&2^{-60}\\0&2^{60}\end{pmatrix},
\qquad b=(0,2^{-60})^T.
\]

LU accepts this well-conditioned matrix. The solve obtains \(x_2=2^{-120}\), and the update \(2^{-60}x_2\) underflows, giving \(x_1=0\). The first residual component has magnitude \(2^{-180}\), while the claimed bound is only \(\gamma_6\,2^{-180}\).

State the componentwise result in permuted coordinates and account for underflow with a justified additive allowance or a domain-valid normwise guarantee. Test both examples against the corrected specification.

**4b. The growth regression checks infinity norms in place of the claimed componentwise inequality.**

`factor/tests/factor_test.cc:1108–1132`, `research/claims/CLM-FACTOR-ROUTINES.yaml:39–41`.

The test takes the maximum residual and maximum permitted error independently. A large allowance in the last row can hide an excessive error in the first row.

For the order-27 double example, perturb the returned first solution component by \(10^{-10}\). The first row then violates its componentwise allowance by several orders of magnitude, while the maximum allowance from the growth column is approximately \(10^{-6}\). The current assertion accepts that error.

Apply the recorded permutation to the residual and compare each component with its corresponding bound. Include a regression whose pivot permutation is nontrivial.

**5. The double least-squares overflow regression does not reach the overflow check.**

`factor/tests/factor_test.cc:1143–1177`, `factor/src/dense_factor.cc:1112–1126,1449–1456`.

For double, the regression chooses diagonal \(2^{-200}\), superdiagonal 1 and order 4. Its rank threshold is \(4u=2^{-51}\). The first diagonal is already below the threshold, so `TallLeastSquares` returns `kNumerical` before applying Q or solving.

Removing the least-squares `FiniteSolution` call would leave this double regression passing. The comment that every diagonal is far above the threshold is false.

Use an upper bidiagonal matrix of order 12 with diagonal \(2^{-45}\), superdiagonal 1 and right-hand side \(2^{500}e_{12}\). Every pivot exceeds \(12u\), while the first solution component has magnitude \(2^{1040}\). Establish that the rank check succeeds and the numerical failure comes from the overflowing solution.

**18. The mixed-scale regression checks relative accuracy only for `SingularValues`.**

`factor/tests/factor_test.cc:607–638,1221–1245`, `research/claims/CLM-FACTOR-ROUTINES.yaml:42–45`.

The claim describes the SVD regression as recovering the singular values to relative precision. `CheckSvd` compares the values returned by `Svd` using the largest singular value as the scale. The separate relative comparison exercises only `SingularValues`.

An `Svd` implementation that returns zero for both small singular values while retaining orthogonal vectors passes the value and reconstruction checks on this example. The separate values-only routine can still pass its relative comparison.

Check each singular value returned by `Svd` against its own nonzero exact magnitude, as the regression already does for `SingularValues`.

### A2 — LAPACK and cuSOLVER

**10. The new one-to-one matcher accepts NaN eigenvalues.**

`factor/tests/factor_parity_test.cc:352–366,748–761`.

`MatchedDistance` accumulates distances using `std::max(worst, distance)`. When `distance` is NaN, the comparison leaves `worst` unchanged. A provider returning four complex values with NaN real parts and zero imaginary parts can therefore obtain a best distance of zero against both the exact spectrum and the finite IMCE spectrum.

The input is the ordinary in-domain normal matrix already constructed by the test. The invalid values are outputs, so the outside-domain exception does not apply.

Require finite real and imaginary parts before matching and reject every nonfinite distance. Add a direct matcher regression for a NaN spectrum alongside the duplicate-eigenvalue case.

### A3 — cuSPARSE

**15. SpMM still passes an invalid leading dimension for a singleton input matrix.**

`cusparse/src/sparse_cusparse.cc:58–99,343–349,360–373`, `cusparse/tests/cusparse_test.cc:365–369`.

Take a 2×2 identity CSR matrix, a contiguous 2×1 row-major B with strides `(1,1)` and a matching 2×1 C. Both operands admit both orders, so `CommonOrder` selects column-major.

The code correctly derives `ldc = 2` through `LeadingDimension`. `DescribeDense` independently takes B's raw second stride, giving `ldb = 1` for a column-major matrix with two rows. This violates the provider descriptor's leading-dimension requirement.

The added regression uses a 1×1 B, for which the raw stride happens to be sufficient.

Use `LeadingDimension` for B as well as C, passing the selected common order into descriptor creation. Add device regressions for a contiguous multirow single-column B and the corresponding single-row case where row-major is selected.

## Non-blocking findings

- `factor/src/dense_factor.cc:846–881,955–982,1030–1061,1391–1420` still does not consistently refuse nonfinite solve factors, right-hand sides or reflector coefficients before writing. The new result scan addresses a different stage of the operation.
- `cusparse/src/sparse_cusparse.cc:524–605` still lacks the scalar-domain refusals required by `docs/OS.md:544–548`.
- The separate cuSPARSE entry points leave the previously identified ADR 0016 common-interface and default-selection questions unresolved.
- `factor/CMakeLists.txt:51` still does not constrain provider discovery to LP64. The specified OpenBLAS configuration is LP64.
- `factor/src/factor_cusolver.cc:56` and `cusparse/src/sparse_cusparse.cc:181` retain thread-local provider handles without destruction.
- `factor/tests/factor_parity_test.cc:909–913,934–939` can skip the large-leading-dimension regression if address reservation fails and checks only A and the pivots after refusal. Check the four accessible output elements too, and ensure the recorded configuration actually executes the case.

## Review coverage

The generated brief matches the requested digest and HEAD `f7350336196c`. I reviewed the single incremental commit and its 21 changed paths, including the claim revisions, previous review record and dependency test record. The previous report's SHA-256 matches its evidence record. The dependency manifest matches the digest recorded by `EVD-DEPS-GCC-18`.

The implementation changes remain within the declared outputs. The additional dependency records concern the prerequisite re-verification. I found no new layer violation, engine-invariant violation or weakening of an existing numerical assertion. The blocking test gaps concern the new or revised evidence claims.

All three factor claims remain proposed. The brief identifies outstanding prerequisite freshness, integration results and passing node evidence. Those pending lifecycle steps are not grounds for this verdict. I ran no project build or tests.

VERDICT: return
