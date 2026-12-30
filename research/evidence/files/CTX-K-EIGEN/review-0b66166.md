SUBJECT: e5a07d168b53a82c5af12675598e6835d8174c2f4855f0f68488ec9c6c6b5436

Reviewer: codex (codex exec --sandbox read-only, reasoning effort medium; it wrote none of the node). Local paths are shortened to <repo> and <home>.

## Findings ledger

| Previous finding | State | Review result |
|---|---|---|
| 1. Generalised Arnoldi missing | Fixed | Implementation and coverage remain intact. |
| 2. Incomplete Lanczos success and invalid locked-vector access | Fixed | Completion guards and missing-slot checks remain intact. |
| 3. Absolute Arnoldi pivot floor | Fixed | Scale-dependent floor and regressions remain intact. |
| 4. LU permutation order | Fixed | Substitution order and independent regression remain intact. |
| 5. Shift-and-invert ordering | Fixed | Assessment before truncation and ordering checks remain intact. |
| 6. Conjugate grouping and assessment | Fixed | Application counts and failure checks remain intact. |
| 7. Numerical operator failure propagation | Fixed | Previously reviewed paths remain intact. |
| 8. Zero iterate classified as indefinite | Fixed | Distinct outcome and regression remain intact. |
| 9. Exact convergence decision | Fixed | Boundary and mixed-convergence tests remain intact. |
| 10. Assertions weaker than the proposed claim | Fixed | Existing corrections and outer acceptance checks remain intact. |
| 11. Refusal snapshots and counters | Fixed | Previously reviewed checks remain intact. |
| 12. Empty imaginary matrix views | Fixed | Both zero-extent orientations remain covered. |
| Count arithmetic and default subspace | Fixed | Guards and documented exception remain intact. |
| Power-vector distance | Open, non-blocking | The indirect inner-product check remains. |
| Clustered eigenvalues | Open, non-blocking | Separate resolution coverage remains absent. |
| 13. Generalised nonsymmetric accuracy statement | Fixed | Conditioning and normalization factors remain intact. |
| 14. Claimed pair coverage and missing-slot handling | Fixed | Independent eigenvalue and missing-slot checks remain intact. |
| Three pseudo-random replacements | Fixed | All three replacements remain available. |
| Large-float-order regression | Open, non-blocking | Direct coverage of the invariance cap remains absent. |
| Incorrect zero-iteration comment | Fixed | Corrected explanation remains intact. |
| 15. Conjugation can erase a nonzero component | Fixed | Exact conjugation and partner assessment remain intact. |
| Ordering of exactly tied conjugate groups | Fixed | Successive group representatives remain checked. |
| 16. Complex sign selection is checked more weakly than claimed | Fixed | Returned-vector property and checks remain intact. |
| Closed-form eigenvalues for the float conjugacy fixture | Open, non-blocking | Existing conjugacy and imaginary-sign checks remain. |
| 17. Exact real-vector sign guarantee fails at a rounding boundary | Fixed | Rounded comparison and regression remain intact. |
| 18. Incorrect scaling in the boundary derivation | Fixed | Corrected significand scaling remains intact. |
| 19. The regression does not establish vector negation | Fixed | Both components retain independent reference comparisons. |

**New blocking findings:** None.

## Review of the tolerance changes

### Float shift-and-invert Arnoldi

`kernels/algebra/eigen/tests/nonsymmetric_test.cc:103–119` and `research/claims/CLM-EIGEN-METHODS.yaml:93–94` agree.

The new inner tolerance of `1e-3` applies exclusively to the float nearest-shift case. Each case constructs fresh options, so the change cannot affect the other selection modes or double precision.

The independent spectrum gives the three eigenvalues nearest 0.7, in order, as

\[
\frac{11}{16},\quad \frac{12}{16},\quad \frac{10}{16}.
\]

The test retains its convergence status, outcome and count assertions, independent eigenvalue selection, residual and normalization checks, ordering checks and conjugacy assertions. The outer relative tolerance remains `1e-3`.

### Inverse iteration near an eigenvalue

`kernels/algebra/eigen/tests/failures_test.cc:126–162` and `research/claims/CLM-EIGEN-METHODS.yaml:165–169` agree.

The explicit inner tolerance of `1e-4` retains the float default and changes the double configuration from `1e-12`. Both near shifts remain exactly representable and distinct from 3.

For the double fixture, the shifted diagonal entry at the target is \(-3\,2^{-40}\). The shifted matrix therefore has a condition number of approximately \(1.06\times10^{13}\). Sensitivity of the computed true residual to rounding is credible in this case.

The independent target remains exactly 3. The outer relative tolerances remain `1e-3` for float and `1e-10` for double, with the original residual and eigenvalue accuracy checks.

The exact-shift refusal loop uses separate options and retains every assertion for inverse iteration, Lanczos and Arnoldi.

### Test strength

`kernels/algebra/eigen/include/imce/kernels/algebra/eigen.h:1130–1165` passes `inner_tolerance` to the inner Krylov solver as its relative tolerance. The outer acceptance calculation is separate.

Neither A1 nor the previous claim requires these two fixtures to converge using the default inner tolerance. Both revised configurations retain the original eigenproblem, requested eigenpairs, independent references and outer accuracy requirements. No acceptance assertion was loosened, skipped or removed.

## Non-blocking observations

The four previous non-blocking observations remain unchanged.

The stated residual-floor explanations are consistent with the reported development investigations. The committed evidence does not independently establish the fused-multiply-add diagnosis or quantify either floor. Krylov stagnation establishes that a cycle failed to reduce the true residual above its threshold. The diagnosis should be understood as the motivation for the fixture settings.

## Scope and records

I reviewed all seven commit messages and the committed diff from `9c8a3011f1b4` through `0b6616627110`. The generated brief matches the requested subject and HEAD.

The committed review-7 report has SHA-256 `2d4f64e358fe364cd221bb44937d2ed435492c7411c5cac1854907dd105ea222`, matching its evidence record. The four recorded test rounds, seal and glue manifest consistently describe the previous subject.

The revised claim is proposed with an empty evidence list. The earlier seal and glue describe the preceding revision and cannot establish freshness for the changed tests. The generated brief correctly identifies A1 as awaiting fresh passing evidence. The four recorded configurations must be rerun before resealing and gluing.

Changes are confined to the declared output and the node's research records. Production code is unchanged. Coverage of all five methods, standard and generalised problem classes, and residual-based acceptance remains intact. I found no new dependency, layer violation or engine-invariant violation.

I did not build the project or run ctest. This verdict covers the committed changes and records.

VERDICT: accept
