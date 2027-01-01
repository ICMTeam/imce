SUBJECT: 70f9ec66636b8b0ee75cd7b3a600919b017c303a23359556ad038b438dd7b587

Reviewer: codex (codex exec --sandbox read-only, reasoning effort medium; it wrote none of the node). Local paths are shortened to <repo> and <home>.

## Findings ledger

| Previous finding | State | Review result |
|---|---|---|
| 1. Generalised Arnoldi missing | Fixed | Implementation and coverage unchanged. |
| 2. Incomplete Lanczos success and invalid locked-vector access | Fixed | Completion guards and missing-slot checks unchanged. |
| 3. Absolute Arnoldi pivot floor | Fixed | Scale-dependent floor and regressions retained. |
| 4. LU permutation order | Fixed | Independent regression retained. |
| 5. Shift-and-invert ordering | Fixed | Assessment and ordering unchanged. |
| 6. Conjugate grouping and assessment | Fixed | Application counts and failure checks retained. |
| 7. Numerical operator failure propagation | Fixed | Propagation paths unchanged. |
| 8. Zero iterate classified as indefinite | Fixed | Distinct outcome retained. |
| 9. Exact convergence decision | Fixed | Existing boundary tests retained. The new fixture has a separate gap below. |
| 10. Assertions weaker than the proposed claim | Fixed | Previously corrected assertions retained. |
| 11. Refusal snapshots and counters | Fixed | Existing coverage retained. |
| 12. Empty imaginary matrix views | Fixed | Both orientations remain covered. |
| Count arithmetic and default subspace | Fixed | Guards and documented exception retained. |
| Power-vector distance | Open, non-blocking | Indirect inner-product check remains. |
| Clustered eigenvalues | Open, non-blocking | Separate resolution coverage remains absent. |
| 13. Generalised nonsymmetric accuracy statement | Fixed | Conditioning and normalization factors retained. |
| 14. Claimed pair coverage and missing-slot handling | Fixed | Existing independent checks retained. |
| Three pseudo-random replacements | Fixed | Implementation unchanged. |
| Large-float-order regression | Open, non-blocking | Direct invariance-cap coverage remains absent. |
| Incorrect zero-iteration comment | Fixed | Corrected explanation retained. |
| 15. Conjugation can erase a nonzero component | Fixed | Exact conjugation retained. |
| Ordering of exactly tied conjugate groups | Fixed | Group ordering checks retained. |
| 16. Complex sign selection checked more weakly than claimed | Fixed | Returned-vector property and checks retained. |
| Closed-form eigenvalues for the float conjugacy fixture | Open, non-blocking | Existing conjugacy and imaginary-sign checks retained. |
| 17. Exact real-vector sign guarantee fails at a rounding boundary | Fixed | Rounded comparison retained. |
| 18. Incorrect scaling in the boundary derivation | Fixed | Corrected derivation retained. |
| 19. Regression does not establish vector negation | Fixed | Both component comparisons retained. |
| **20. New default-tolerance test can accept an unwanted eigenpair** | **Open, blocking** | The conditioning allowance exceeds the spectral separation. |
| **21. New default-tolerance test can accept a missed convergence criterion** | **Open, blocking** | The success branch omits the independent convergence decision. |

## New blocking findings

### 20. The float success branch can accept an unwanted eigenpair

**Locations:** `kernels/algebra/eigen/tests/nonsymmetric_test.cc:146–153`, `kernels/algebra/eigen/tests/eigen_test_support.h:761–783`, `research/claims/CLM-EIGEN-METHODS.yaml:95–100`.

The new claim explicitly promises that an OK result contains the wanted pairs. The independent spectrum gives the three nearest eigenvalues to 0.7, in order, as \(11/16,\ 12/16,\ 10/16\).

`CheckAll` uses the fixture's Frobenius conditioning factor

\[
\kappa_F(S)=\sqrt{63\cdot528}\approx182.38.
\]

Consequently, a residual meeting the float convergence threshold can admit an eigenvalue error larger than the spacing \(1/16\).

**Failing scenario.** Keep the first two wanted pairs correct. For the third, take the eigenvector belonging to \(9/16\), the unwanted neighbouring eigenvalue, and perturb it slightly. With one-based indices, use

\[
x=\operatorname{float}(1/\sqrt2)(e_{28}+e_{29})
  +3\,2^{-15}e_1.
\]

The fixture construction gives \(Ae_1=5e_1+3e_2\). Taking the Rayleigh quotient of this vector produces approximately

| Quantity | Value |
|---|---:|
| Returned eigenvalue | 0.5625000372 |
| Residual \(R\) | 0.0004903964 |
| Convergence threshold | 0.0005625000 |
| Allowed eigenvalue error \(\kappa_F(S)R\) | 0.08944055 |
| Error against the wanted \(10/16\) | 0.06249996 |

The wrong eigenpair passes the residual, eigenvalue, normalization, sign and ordering checks. Its imaginary part is zero, so conjugacy imposes no additional restriction. A successful report with three converged pairs therefore passes the new test despite omitting the third wanted eigenvalue.

**Fix:** Retain `CheckAll` and independently require each returned eigenvalue to lie within a disjoint neighbourhood of its intended exact eigenvalue. For this fixture, a strict distance below \(1/32\) suffices. Apply the additional check to the new success branch.

### 21. The success branch does not establish that every reported residual meets its criterion

**Locations:** `kernels/algebra/eigen/tests/nonsymmetric_test.cc:146–153`, `kernels/algebra/eigen/tests/eigen_test_support.h:679–697,719–756`, `research/claims/CLM-EIGEN-METHODS.yaml:95–100`.

`ExpectConverged` checks the solver's status, outcome and count. `CheckAll` checks the independently calculated residual with its rounding allowance and compares the reported residual against that calculated residual with another allowance. Neither requires the reported residual itself to satisfy \(\rho\leq\theta\).

The new claim expressly excludes an OK pair that misses its criterion.

**Failing scenario.** For the intended third eigenvalue \(10/16\), use

\[
x=\operatorname{float}(1/\sqrt2)(e_{29}+e_{30})
  +\operatorname{float}(0.000117912663)e_1.
\]

Its Rayleigh quotient is approximately \(0.6250000608\). The residual and threshold are approximately

\[
R=0.0006255000015,\qquad
\theta=0.0006250000545.
\]

A solver reporting \(\rho=R\), OK and three converged pairs would violate the convergence criterion by approximately \(5.0\times10^{-7}\). Nevertheless, the independently evaluated residual is within `CheckPair`'s allowed rounding margin, the reported-residual discrepancy is zero, and the eigenvalue, normalization, sign and ordering checks pass.

This example also passes the additional spectral separation check proposed for finding 20. The two defects are independent.

**Fix:** In the success branch, retain the existing checks and add the existing independent decision helper:

```cpp
EXPECT_TRUE(CheckCall<T>(s.a, nullptr, run.out, run.status,
                         run.report, TauR<T>(), 0.0));
```

`CheckCall` independently evaluates the thresholds, checks the converged count and rejects ambiguous boundary cases.

## Non-blocking observations

- The four earlier non-blocking findings remain unchanged.
- The float failure branch checks the numerical status, exact message, outer outcome and a non-converged, non-default inner outcome. Adding `EXPECT_EQ(run.report.converged, 0)` would directly cover the header's statement about reporting converged pairs after an inner failure.
- The known residual-floor explanation remains consistent with the earlier investigation. The disjunctive test alone cannot establish that fused multiply-adds cause stagnation on a particular configuration.

## Scope, acceptance and records

I reviewed the Eigen changes and their commit messages in `0b6616627110..9ebd3652e29b`, including the previous review, second test round, reseal and glue records, and the layer-end change at `9ebd3652e29b`.

The requested brief exceeded the tool's default 60,000-character limit. Regenerating it with `--limit 100000` produced the requested subject. HEAD also matches the requested commit.

The committed review-8 report has SHA-256 `52bfbb0e0a876566bfdf98f5843a0df537cabe16153a98f305b0cace0f58060d`, matching its evidence record. The four second-round passing records and the earlier glue consistently identify the previous Eigen content.

The current brief correctly identifies the Eigen claim and prerequisite records as stale. Fresh evidence is still required before resealing and gluing. The unrecorded host trial was excluded from this judgment.

The layer-end Eigen change is confined to its declared output and claim. Production solver behavior is unchanged. The existing five-method coverage of standard and generalised problems remains intact, and no existing assertion was weakened. I found no new dependency, layer or engine-invariant violation.

Keeping the float default is defensible. The two blocking findings concern the strength of the newly added test against its explicit claim. Neither requires changing the production tolerance.

I did not build the project or run ctest. Both counterexamples were derived independently from the committed fixture.

VERDICT: return
