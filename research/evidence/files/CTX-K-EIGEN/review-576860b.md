SUBJECT: 629c0e726fc388a54638ee26826bd20b6f24036c4e774d85a6334045d585eb55

Reviewer: codex (codex exec --sandbox read-only, reasoning effort medium; it wrote none of the node). Local paths are shortened to <repo> and <home>.

## Findings ledger

| Previous finding | State | Review result |
|---|---|---|
| 1. Generalised Arnoldi missing | Fixed | Implementation and coverage remain intact. |
| 2. Incomplete Lanczos success and invalid locked-vector access | Fixed | Completion guards and missing-slot checks remain intact. |
| 3. Absolute Arnoldi pivot floor | Fixed | Scale-dependent floor and regressions remain intact. |
| 4. LU permutation order | Fixed | Corrected substitution order and independent regression remain intact. |
| 5. Shift-and-invert ordering | Fixed | Assessment before truncation remains intact. |
| 6. Conjugate grouping and assessment | Fixed | Independent application counts and sixth-call failure checks remain intact. |
| 7. Numerical operator failure propagation | Fixed | Previously reviewed paths remain intact. |
| 8. Zero iterate classified as indefinite | Fixed | Distinct outcome and tests remain intact. |
| 9. Exact convergence decision | Fixed | Boundary and mixed-convergence tests remain intact. |
| 10. Assertions weaker than the proposed claim | Fixed | Previously identified corrections remain intact. |
| 11. Refusal snapshots and counters | Fixed | Previously reviewed checks remain intact. |
| 12. Empty imaginary matrix views | Fixed | Both zero-extent orientations remain covered. |
| Count arithmetic and default subspace | Fixed | Guards and documented exception remain intact. |
| Power-vector distance | Open, non-blocking | The indirect inner-product check remains. |
| Clustered eigenvalues | Open, non-blocking | Separate resolution coverage remains absent. |
| 13. Generalised nonsymmetric accuracy statement | Fixed | Corrected conditioning and normalization factors remain intact. |
| 14. Claimed pair coverage and missing-slot handling | Fixed | Determinism coverage retains the independent eigenvalue check. |
| Three pseudo-random replacements | Fixed | The three replacements remain available. |
| Large-float-order regression | Open, non-blocking | Direct coverage of the invariance cap remains absent. |
| Incorrect zero-iteration comment | Fixed | Corrected explanation remains intact. |
| 15. Conjugation can erase a nonzero component | Fixed | Exact conjugation and independent partner assessment remain intact. |
| Ordering of exactly tied conjugate groups | Fixed | Successive group representatives remain checked. |
| 16. Complex sign selection is checked more weakly than claimed | Fixed | The complex returned-vector property and its checks remain unchanged. |
| Closed-form eigenvalues for the float conjugacy fixture | Open, non-blocking | The fixture retains its existing call, conjugacy and imaginary-sign checks. |
| 17. Exact real-vector sign guarantee fails at a rounding boundary | Fixed | The rounded comparison matches production and the revised oracle. The boundary regression distinguishes it from exact selection. |
| **New finding 18. Incorrect scaling in the boundary derivation** | **Open** | The new claim and regression comment state false arithmetic equalities. |
| **New finding 19. The regression does not establish vector negation** | **Open** | The below-threshold fixture accepts an unrelated normalized eigenvector, including one with a zero first component. |

## Blocking findings

### 18. The boundary derivation mixes integer significands and normalized components

**`research/claims/CLM-EIGEN-METHODS.yaml:126–128`, `kernels/algebra/eigen/tests/decisions_test.cc:474–478`**

The claim defines the normalized vector as \((X,-M)2^{-53}\), with integer \(X,M\), and then states

\[
\operatorname{fl}((1-2^{-10})M)=|x_1|.
\]

The regression comment instead states

\[
(1-2^{-10})M\,2^{53}=X+499/1024.
\]

Both equalities are false with the integer \(M\) defined immediately before them.

**Failing scenario.** The new regression's own boundary fixture gives

\[
X=6365939505151013,\qquad M=6372162319916557.
\]

Independent arithmetic confirms

\[
1023M-1024X=499.
\]

Consequently,

\[
\frac{1023}{1024}M=X+\frac{499}{1024},
\]

which rounds to \(X\), whereas \(|x_1|=X2^{-53}\).

The production comparison and executable integer assertions are correct. The new mathematical statement in the proposed claim is false as written.

**Fix.** Use distinct symbols for the integer significand and the returned maximum modulus. For example, with integers \(X,N\) and \(m=N2^{-53}\), write

\[
1023N-1024X=499,\qquad
\operatorname{fl}\left(\frac{1023}{1024}m\right)
=X2^{-53}=|x_1|
<\frac{1023}{1024}m.
\]

Remove the extraneous \(2^{53}\) multiplier in the regression comment when using integer \(N\).

### 19. The below-threshold assertion is weaker than the claimed vector negation

**`research/claims/CLM-EIGEN-METHODS.yaml:124–126`, `kernels/algebra/eigen/tests/decisions_test.cc:500–519`, `kernels/algebra/eigen/tests/eigen_test_support.h:639–707,719–753`**

The claim says that the solver negates the vector for \(r=1023/1024-2^{-20}\). The regression checks only

```cpp
EXPECT_EQ(x0 > 0.0, c.first);
EXPECT_EQ(x1 > 0.0, !c.first);
```

For this case, `c.first` is false. These assertions permit `x0 == 0`, and neither component's magnitude is checked against the independently normalized start vector. The integer assertions apply exclusively to the boundary case.

**Failing scenario.** Suppose a defective sign correction returns \(x=(0,1)^T\) for the below-threshold fixture, with eigenvalue 1, residual 0 and a successful report.

Every check in that fixture passes.

- The identity matrix gives exactly zero residual.
- The vector has unit norm.
- `SignRule` correctly selects its positive second component.
- `x0 > 0.0` is false and `x1 > 0.0` is true.

The returned vector is nevertheless different from the required negated normalized start,

\[
\frac{(-r,1)^T}{\sqrt{1+r^2}}.
\]

The identity matrix makes this distinction important because every normalized direction is an eigenvector.

**Fix.** Independently compute the expected normalized components from each fixture's \(r\) using long-double arithmetic and the predetermined orientation. Compare both returned components against those values with a small rounding allowance. Retain the boundary integer assertions. Alternatively, narrow the fixture claim to the component signs actually demonstrated and check both signs strictly.

## Resolution of finding 17

The revised general real-vector rule is sound.

`eigen.h:80–87,1289–1305,1333–1343` specifies and implements the same rounded binary64 multiplication and inclusive comparison. Negation preserves the component magnitudes used for selection.

`eigen_test_support.h:603–620` independently evaluates that specified comparison on the returned vector. Its separate complex branch retains the previous lower and upper bounds without additional slack.

Independent arithmetic for the three regression inputs gives the following differences, using integer significands for the normalized component magnitudes.

| Input \(r\) | \(1023M-1024X\) | Expected selected component |
|---|---:|---|
| \(1023/1024+2^{-20}\) | −6222811797837 | First |
| \(1023/1024-2^{-20}\) | 6222817732495 | Second |
| \(1023/1024\) | 499 | First, after rounding |

The boundary fixture therefore detects replacement of the specified rounded comparison with an exact comparison. Findings 18 and 19 concern the new derivation and regression coverage independently of that resolution.

## Non-blocking observations

The four previous non-blocking observations remain unchanged.

- Direct signed-vector distance would clarify the power-vector accuracy check.
- A separate cluster-resolution assertion would strengthen the float multiplicity fixture.
- The large-order float invariance cap lacks a focused regression.
- The float conjugacy fixture could additionally check its closed-form eigenvalues.

## Scope and records

I reviewed both commit messages and the committed changes from `1737910554f5` through `576860b4b6c8`. The generated brief matches the requested subject.

The review-5 report has SHA-256 `76e8e0e6de39af066c627a15b64f20cc014c9eb8a7e91a7b6ca6259a132a4e30`, matching its evidence record. The evidence and run log preserve the reviewed commit and failing verdict.

Changes are confined to the declared output and the node's research records. Production executable code is unchanged. I found no new dependency, layer violation or engine-invariant violation. The existing suites retain coverage of all five methods and their stated standard and generalised problem classes under A1.

The claim remains proposed. Passing test and integration evidence remain outstanding in the brief. I did not build the project or run ctest. This review used source inspection and independent arithmetic.

VERDICT: return
