SUBJECT: c0206a20c5ac7a8cdd2410f138c93bb9abf1d06ab0111b769a8e83a75d22e741

Reviewer: codex (codex exec --sandbox read-only, reasoning effort medium; it wrote none of the node). Local paths are shortened to <repo> and <home>.

## Findings ledger

| Previous finding | State | Review result |
|---|---|---|
| 1. Generalised Arnoldi missing | Fixed | Implementation and coverage remain intact. |
| 2. Incomplete Lanczos success and invalid locked-vector access | Fixed | Completion guards and missing-slot checks remain intact. |
| 3. Absolute Arnoldi pivot floor | Fixed | Scale-dependent floor and regressions remain intact. |
| 4. LU permutation order | Fixed | Corrected substitution order and independent regression remain intact. |
| 5. Shift-and-invert ordering | Fixed | Assessment before truncation remains intact. |
| 6. Conjugate grouping and assessment | Fixed | Application counts and sixth-call failure checks remain intact. |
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
| 16. Complex sign selection is checked more weakly than claimed | Fixed | The returned-vector property and its checks remain unchanged. |
| Closed-form eigenvalues for the float conjugacy fixture | Open, non-blocking | Existing conjugacy and imaginary-sign checks remain. |
| 17. Exact real-vector sign guarantee fails at a rounding boundary | Fixed | The rounded comparison remains consistent with production and the oracle. |
| 18. Incorrect scaling in the boundary derivation | Fixed | The claim and regression comment now distinguish integer significands from normalized magnitudes. |
| 19. The regression does not establish vector negation | Fixed | Both components are compared against an independently normalized and oriented reference for every fixture. |

**New findings:** None.

## Resolution of finding 18

`research/claims/CLM-EIGEN-METHODS.yaml:127–130` and `kernels/algebra/eigen/tests/decisions_test.cc:474–482,510–521` now agree.

Independent integer arithmetic gives

\[
X=6365939505151013,\qquad N=6372162319916557,
\]
\[
1023N-1024X=499.
\]

Both integer products fit in signed 64-bit arithmetic. Both significands lie in \([2^{52},2^{53})\), where binary64 spacing is one. Consequently,

\[
\frac{1023}{1024}N=X+\frac{499}{1024}
\]

rounds to \(X\), since \(499/1024<1/2\). Scaling by \(2^{-53}\) gives the corrected equality and strict inequality

\[
\operatorname{fl}\!\left(\frac{1023}{1024}m\right)
=X2^{-53}=|x_1|
<\frac{1023}{1024}m,\qquad m=N2^{-53}.
\]

Independent binary64 arithmetic also reproduces the expected selection for all three fixtures.

| Input \(r\) | \(1023N-1024X\) | Selected component |
|---|---:|---|
| \(1023/1024+2^{-20}\) | −6222811797837 | First |
| \(1023/1024-2^{-20}\) | 6222817732495 | Second |
| \(1023/1024\) | 499 | First, after rounding |

The corrected derivation is sound.

## Resolution of finding 19

`kernels/algebra/eigen/tests/decisions_test.cc:493–494,522–531` computes the reference from the fixture input \(r\) and its predetermined orientation \(s\in\{1,-1\}\):

\[
x_{\mathrm{ref}}=\frac{s(r,-1)^T}{\sqrt{1+r^2}}.
\]

Both components are evaluated in long double and checked individually with absolute tolerance \(2^{-50}\), matching `research/claims/CLM-EIGEN-METHODS.yaml:125–128`.

The previous counterexample \(x=(0,1)^T\) fails both component comparisons for the below-threshold fixture. The component bounds also exclude zero and incorrect signs in every fixture. The existing sign checks, integer boundary assertions and residual checks remain in place.

The reference is independent of the solver's returned values and sign-selection implementation. No assertion was weakened.

## Non-blocking observations

The four previous non-blocking observations remain unchanged.

- Direct signed-vector distance would clarify the power-vector accuracy check.
- A separate cluster-resolution assertion would strengthen the float multiplicity fixture.
- The large-order float invariance cap lacks a focused regression.
- The float conjugacy fixture could additionally check its closed-form eigenvalues.

## Scope and records

I reviewed both commit messages and the committed diff from `576860b4b6c8` through `9c8a3011f1b4`. The generated brief matches the requested subject and HEAD.

The committed review-6 report has SHA-256 `b310419ad39e692a160bf3cc45033105eb52a0e474b7ec7cec4daa8fc8a304e1`, matching `EVD-EIGEN-REVIEW-6`. Its evidence record and run-log entry preserve the reviewed commit and failing verdict.

Changes are confined to the declared output and the node's research records. Production code is unchanged. The existing suites retain coverage of all five methods, standard and generalised problem classes, and residual-based acceptance under A1. I found no new dependency, layer violation or engine-invariant violation.

The claim remains proposed. Passing test and integration evidence remain outstanding before gluing. I did not build the project or run ctest. This verdict covers the committed source, tests, records and independently checked arithmetic.

VERDICT: accept
