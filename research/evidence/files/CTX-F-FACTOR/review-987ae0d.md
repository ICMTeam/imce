SUBJECT: b0a6bb74890072c339fb0f7a5fc0c1be2b760abfb8882891b480bfbf8e2ff35f

Reviewer: codex (codex exec --sandbox read-only, reasoning effort high; it wrote none of the node). Local paths are shortened to <repo> and <home>.

## Blocking findings

Paths prefixed `factor/` are relative to `foundation/linalg/`. Paths prefixed `cusparse/` are relative to `foundation/sparse/`.

### A1 — Dense factorisations

1. **SVD can return a zero singular vector.** `factor/src/dense_factor.cc:492–525,570–577`. Take an 8×8 Hadamard matrix and replace its last column with zeros. The seven surviving columns are orthogonal. After their normalization, the projection of every coordinate vector onto their orthogonal complement has norm \(1/\sqrt8\). `Complete` requires a norm greater than 0.5, so every candidate fails. It silently leaves the last column zero and `Svd` returns success. The orthogonality error is at least 1. Select the candidate with the largest remaining norm, normalize it using an appropriate numerical threshold, and propagate failure if completion fails. Add this exact regression.

2. **The one-sided Jacobi convergence check loses entire columns through underflow.** `factor/src/factor_kernels.h:644–658`, `factor/src/dense_factor.cc:612–641`. In float, use the three columns \(2^{60}e_1,\ 2^{-60}e_2,\ 2^{-60}(e_2+e_3)\). Every input is within the OS domain. Global scaling makes the small entries \(2^{-121}\), so their squared norms and mutual inner product round to zero. Jacobi declares convergence, while `Norm2` subsequently normalizes both columns. Their inner product is approximately \(1/\sqrt2\). Compute the pairwise correlations and rotations with scaling that preserves their relative magnitudes. Check orthogonality on mixed-scale matrices.

3. **LU can accept an exactly singular matrix and return a nonzero determinant.** `factor/src/factor_kernels.h:121–148`, `factor/src/dense_factor.cc:373–382,1482–1494`. In float, construct a 10×10 matrix whose first nine columns have diagonal 1, every entry below the diagonal −1, and zeros above. Set the last column to
   \[
   (2^{-25},1,-2,0,0,0,0,0,0,-2^{-17})^T.
   \]
   Exact elimination gives a zero final pivot. Float elimination loses the first tiny additions and instead gives a final pivot of \(-2^{-17}\), exceeding \(10u\cdot2\). LU, determinant and inverse consequently pass the singularity check. The qualification in `dense_factor.h:43–46` narrows A1's singular-input requirement. Supplement the pivot test with a reliable numerical-rank or reciprocal-condition check and add this regression.

4. **LU growth violates the claimed backward stability, including on modest integer data.** `factor/src/factor_kernels.h:141–145,160–174`, `factor/include/imce/foundation/linalg/dense_factor.h:51–63`. Use the same first-column pattern as finding 3 at order 27, with the entire last column equal to 1. Solve in float for a right-hand side of ones except for −1 in its last position. Forward substitution rounds \(2^{26}-2\) to \(2^{26}\). Back substitution returns \(e_{27}\), giving a residual of magnitude 2 in the last row, far outside the stated solve bound. At order 69, scaling the matrix by \(2^{60}\) also makes the last pivot overflow, and `SmallDiagonal` accepts positive infinity. Detect excessive growth and nonfinite factors or solutions, using a stable fallback, refinement or a numerical failure status. Test both cases.

5. **Solves can return success with an infinite result even without LU growth.** `factor/src/factor_kernels.h:167–173`, `factor/src/dense_factor.cc:721–729,448–456,952–953`. In float, take a 4×4 upper bidiagonal matrix with diagonal \(2^{-20}\), superdiagonal 1 and right-hand side \(2^{60}e_4\). Every pivot exceeds the threshold. The solution's first component is \(-2^{140}\), outside the representable float range. The IMCE LU solve and tall least-squares path nevertheless return OK. Apply checked numerical-result handling to the solves, least squares and inverse across providers. Add in-domain overflow regressions.

6. **Pivoted QR forms an invalid reference for an empty matrix.** `factor/src/factor_kernels.h:566–569`. A valid 0×3 array has null data under `array_view.h:213–215`. `QrPivoted` evaluates `&a(0,j)` for each column even though `Norm2` receives length zero. The matrix accessor dereferences null and performs invalid pointer arithmetic. Handle zero rows before taking any element address, initialize the permutation to identity, and test a 0×3 array produced by `CreateArray`.

7. **The refusal tests do not establish preservation after each refusal.** `factor/tests/factor_checks_test.cc:182–204,224–263,283–304,343–377,389–395,409–434,449–471,486–528`. The tests batch calls and compare only selected operands afterward. For example, an invalid-layout `LuFactor` that writes `p[0]` still passes the layout test. Two refusals that negate the same matrix restore it before the comparison. Some cases also contain multiple independent reasons for refusal, including the aliased SVD outputs at lines 195, 292 and 362. Give each case otherwise valid, distinct operands and compare every operand with its snapshot immediately after that call.

### A2 — LAPACK and cuSOLVER

8. **The provider Cholesky check can miss equality at the singular threshold.** `factor/src/dense_factor.cc:316–319,767–776`. For double `diag(2, 2^-51)`, the second pivot is exactly the threshold. IMCE rejects it directly. The provider path squares the rounded square root, which rounds above the threshold for this value. Consequently a successful provider factorization can be accepted at equality. Compare against the threshold in a way that accounts for square-root rounding, and exercise equality and adjacent representable pivots on every provider. The current parity reports at `factor/tests/factor_parity_test.cc:656–699` omit this boundary.

9. **The least-squares parity check is weaker than its published bound.** `factor/tests/factor_parity_test.cc:11–17,582–607`. The test substitutes the full right-hand-side norm for the residual norm. In the wide case it even includes the unused trailing rows and grants the residual term to a consistent system. It also uses \(20nu\) where the stated solution bound uses \(10nu\). Two implementations returning the same incorrect solution would pass without satisfying any independent least-squares check. Evaluate the actual residual from the input rows, enforce the stated tolerance for each shape, and independently check the normal equations or minimum-norm solution on both paths.

10. **General-eigenvalue parity is neither one-to-one nor checked at the claimed tolerance.** `factor/tests/factor_parity_test.cc:608–635`, `research/claims/CLM-FACTOR-PROVIDERS.yaml:18–21`. A LAPACK result containing four copies of −3 passes because every computed value independently chooses its nearest exact eigenvalue. The test never matches the two providers' spectra and uses \(50nu\cdot2\|A\|_F\) per path instead of establishing the claimed \(40nu\,s\) agreement. Require a bijection with the exact spectrum, preserving multiplicities, and check the matched provider differences directly.

11. **Several other provider checks fall short of the stated evidence.** `factor/tests/factor_parity_test.cc:429–473,530–553,637–653`. Pivoted QR checks the permutation and reconstruction but omits orthogonality and direct R agreement. The symmetric eigenvector residual uses \(10\sqrt n\) in place of the tighter actual Frobenius norm. The determinant comparison uses only the IMCE determinant as its numerical reference, so a shared sign or scaling error passes. Enforce the applicable published bounds on each path and compare both determinants with an independent reference, obtainable from the chosen singular values and orthogonal constructions.

12. **The claim's condition-number description is false.** `research/claims/CLM-FACTOR-PROVIDERS.yaml:16–17`, `factor/tests/factor_parity_test.cc:247–255,437–442,486–489,529–535`. The claim describes condition numbers at most 10. The SVD construction explicitly sets a singular value to zero. The order-24 symmetric example has spectral condition number 23. Even the Frobenius condition measure used by the test is at least the order for square nonsingular matrices. Describe the actual matrix families and identify precisely which condition measure and bound apply to each.

13. **The claimed LP64 extent refusal is incomplete and untested.** `factor/src/factor_lapack.cc:365–370`, `factor/src/dense_factor.cc:1218–1244,935–952,1520–1539`. `QrApplyQ` accepts a valid empty factor of shape 0×(`INT_MAX+1`) because only the reduced reflector count is checked. In compound operations, a leading dimension exceeding the provider limit can also be detected only after earlier operands have been overwritten. Preflight every relevant extent and leading dimension before work begins. Add `kOverflow` and preservation tests, including empty views requiring no large allocation.

### A3 — cuSPARSE

14. **The missing-diagonal refusal occurs in the wrong order.** `cusparse/src/sparse_cusparse.cc:542–560`, `cusparse/include/imce/foundation/sparse/sparse_cusparse.h:45–54`, `cusparse/tests/cusparse_test.cc:152–155,173–181`. The claim and header put the sparse checks first. `Small()` has no diagonal entry in row 2. A non-unit solve on that host matrix returns the provider or host-space error before `LevelsOf` checks the diagonal. The tests explicitly expect that later check to take precedence. Perform the missing-diagonal validation in the documented order and use a structurally valid matrix for separate availability and host-space tests.

15. **SpMM rejects valid matching row-major operands.** `cusparse/src/sparse_cusparse.cc:55–66,514–518`. For a 2×1 CSR matrix, a 1×1 row-major B and a 2×1 row-major C, both dense operands have strides `(1,1)`. `OrderOf` classifies B as column-major and C as row-major, producing `kInvalidArgument` although both admit the same row-major description. A default column-major B with zero rows also has strides `(1,0)`, preventing the promised no-column scaling path. Determine a common admissible order, accounting for singleton and empty dimensions, and test both cases.

16. **The sparse refusal and convention checks omit claimed behavior.** `cusparse/tests/cusparse_test.cc:86–115,128–156,169–182,203–217,223–249`, `cusparse/tests/cusparse_parity_test.cc:104–118`. A refused SpMM may overwrite C without failing any assertion. The strided outputs are likewise unchecked. The no-provider helper tests only SpMV and does nothing in CPU builds. The SpMM convention tests omit the no-column case and the alpha-zero, beta-one preservation case. Check each output immediately after each refusal, exercise all three routines in the applicable configurations, and add the missing convention cases with independent expected values.

17. **The host scaling path can terminate instead of returning an allocation error.** `cusparse/src/sparse_cusparse.cc:226–235`, `cusparse/include/imce/foundation/sparse/sparse_cusparse.h:54–55`. With a nonempty output, zero alpha and nonzero beta, `ScaleOutput` constructs a potentially large `std::vector` inside a `noexcept` function. Host allocation failure invokes termination. Use the checked host-buffer allocation interface and propagate its status.

## Non-blocking findings

- `factor/src/dense_factor.cc:696–730,786–812,857–887,1210–1278` does not consistently enforce the documented nonfinite-input refusal for solve factors, right-hand sides or reflector coefficients. The SVD nonfinite test also aliases its outputs. These numerical counterexamples are outside the specified domain.
- `cusparse/src/sparse_cusparse.cc:485–565` lacks the constant-cost domain checks and corresponding refusal tests for scalar alpha and beta required by `docs/OS.md:544–548`. Out-of-domain counterexamples are non-blocking under the supplied review rule.
- The separate cuSPARSE calls are accurately disclosed. They leave the common-interface and default-selection provisions of ADR 0016 items 2 and 4 unresolved.
- `factor/CMakeLists.txt:51` does not constrain LAPACK discovery to LP64 despite the hard-coded 32-bit ABI. The specified OpenBLAS environment is LP64.
- `factor/src/factor_kernels.h:945–949` permits one additional Francis iteration beyond the documented \(30n\) limit.
- Both CUDA providers retain thread-local handles without destruction. Repeated creation of short-lived host threads can accumulate provider resources.

## Review coverage

The generated brief matches the requested digest and commit `987ae0db8f77`. I reviewed all 27 changed paths against `a703c1f`. The changes are confined to the declared outputs, node records and the authorized dependency entries. All four requested dependency entries are present in one edit. I found no weakening of pre-existing tests, upper-layer vendor dependency or engine-invariant violation.

The three claims remain proposed, with no committed CTX-F-FACTOR result evidence at the reviewed commit. The concurrent test rounds and prerequisite re-verifications therefore remain unverified. Their pending status is not a reason for this verdict. I ran no project build or tests.

VERDICT: return
