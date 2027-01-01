SUBJECT: f38b84546af637d3c4f0bc1e39bd47b034ecce32c385f39695f130d261aaf8e5

Reviewer: codex (codex exec --sandbox read-only, reasoning effort medium; it wrote none of the node). Local paths are shortened to <repo> and <home>.

## Findings ledger

| Previous finding | State | Review result |
|---|---|---|
| 1. Generalised Arnoldi missing | Fixed | Implementation and coverage retained. |
| 2. Incomplete Lanczos success and invalid locked-vector access | Fixed | Completion guards and missing-slot checks retained. |
| 3. Absolute Arnoldi pivot floor | Fixed | Scale-dependent floor and regressions retained. |
| 4. LU permutation order | Fixed | Independent regression retained. |
| 5. Shift-and-invert ordering | Fixed | Assessment and ordering unchanged. |
| 6. Conjugate grouping and assessment | Fixed | Existing checks retained. |
| 7. Numerical operator failure propagation | Fixed | Propagation paths unchanged. |
| 8. Zero iterate classified as indefinite | Fixed | Distinct outcome retained. |
| 9. Exact convergence decision | Fixed | Boundary tests retained. |
| 10. Assertions weaker than the proposed claim | Fixed | Previously corrected assertions retained. |
| 11. Refusal snapshots and counters | Fixed | Coverage unchanged. |
| 12. Empty imaginary matrix views | Fixed | Both orientations remain covered. |
| Count arithmetic and default subspace | Fixed | Guards and documented exception retained. |
| Power-vector distance | Open, non-blocking | Indirect inner-product check remains. |
| Clustered eigenvalues | Open, non-blocking | Separate resolution coverage remains absent. |
| 13. Generalised nonsymmetric accuracy statement | Fixed | Conditioning and normalization factors retained. |
| 14. Claimed pair coverage and missing-slot handling | Fixed | Independent checks retained. |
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
| **20. Default-tolerance test can accept an unwanted eigenpair** | **Fixed** | Strict per-slot spectral separation rejects the previous counterexample. |
| **21. Default-tolerance test can accept a missed convergence criterion** | **Fixed** | `CheckCall` independently decides every reported residual and verifies the count and status. |
| Inner-failure converged count | Withdrawn | The revised header removes the additional guarantee about reporting converged pairs. |
| Fused multiply-add explanation | Open, non-blocking | The disjunctive test alone cannot establish the cause of stagnation. |
| **22. New spectral-spacing statement is false as written** | **Open, blocking** | The minimum separation is \(1/16\). The individual distances are not all \(1/16\). |

## New blocking finding

### 22. The claim asserts an incorrect exact spectral spacing

**Locations**

- `research/claims/CLM-EIGEN-METHODS.yaml:99–100`
- `kernels/algebra/eigen/tests/nonsymmetric_test.cc:158–160`

The revised claim says “the wanted ones 1/16 from every other”. The accompanying comment explicitly says that the three wanted eigenvalues are \(1/16\) apart from each other and from every other eigenvalue.

**Failing scenario**

The committed order-32 fixture itself supplies a counterexample. Its real spectrum includes every multiple of \(1/16\) from \(-13/16\) through \(12/16\). The three eigenvalues nearest \(0.7\), in order, are

\[
11/16,\quad 12/16,\quad 10/16.
\]

Their pairwise distances are

| Eigenvalues | Distance |
|---|---:|
| \(11/16,\ 12/16\) | \(1/16\) |
| \(11/16,\ 10/16\) | \(1/16\) |
| \(12/16,\ 10/16\) | \(2/16\) |

Even restricting “every other” to unwanted eigenvalues leaves the assertion false. For example, the distance from \(12/16\) to \(9/16\) is \(3/16\).

These are exact, representable values in both precisions, within the numeric domain. No rounding, overflow or underflow is involved.

**Fix**

Change the claim and matching comment to state the lower bound explicitly, for example:

> Each wanted eigenvalue is at least \(1/16\) from every other eigenvalue, and each returned value lies strictly within \(1/32\) of its corresponding wanted eigenvalue.

The existing strict `EXPECT_LT` check is correct and should remain unchanged. The defect is confined to the newly added mathematical statement. It meets the specified blocking bar because the claim is false as stated.

## Verification of the previous blockers

### Finding 20

`kernels/algebra/eigen/tests/nonsymmetric_test.cc:161–167` compares each returned complex eigenvalue against the corresponding independently constructed wanted eigenvalue using a strict radius of \(1/32\).

The exact spectrum has minimum separation \(1/16\) around each wanted eigenvalue. Consequently, these open neighbourhoods are disjoint.

The previous counterexample returns approximately \(0.5625000372\) in the third slot, giving

\[
|0.5625000372-0.625|
\approx 0.0624999628 > 0.03125.
\]

The new assertion rejects it. The original residual, conditioning, normalization, sign, ordering and conjugacy assertions remain in place.

### Finding 21

`kernels/algebra/eigen/tests/nonsymmetric_test.cc:155–157` now invokes `CheckCall` in the success branch for both precisions.

The helper in `kernels/algebra/eigen/tests/eigen_test_support.h:719–756` independently computes

\[
\theta_j=\max(\tau_a,\tau_r|\lambda_j|\|Bx_j\|_2)
\]

using long-double arithmetic and the returned vector. It rejects ambiguous boundary cases, counts the reported residuals satisfying the criterion, and compares that count with both the report and the status.

The previous counterexample has

\[
\rho\approx0.0006255000015
>
\theta\approx0.0006250000545.
\]

It cannot pass the new success branch. The independent decision supplements the existing residual accuracy check.

## Non-blocking observations

- The four earlier non-blocking coverage observations remain unchanged.
- The revised `eigen.h:372–376` documentation agrees with the numerical inner-solve failure path at `eigen.h:1153–1156`. The existing failure branch checks the numerical status, message, outer outcome and non-default, non-converged inner outcome. There is no need to introduce a zero-count assertion for the revised sentence.
- The default-tolerance test permits the documented float outcomes. Establishing fused multiply-adds as the cause of stagnation still requires separate experimental evidence.

## Scope, acceptance and records

I reviewed the committed diff and commit messages for `9ebd3652e29b..46f7ee0e5357`, covering the review-9 evidence commit and the subsequent fix.

The requested brief exceeded the default 60,000-character limit. Regenerating it with `--limit 100000` produced the requested review digest. HEAD matches `46f7ee0e5357ef47f6168e7e1dd47ed5eddee8eb`.

The committed review-9 report has SHA-256 `b3f846bbb31d1af1da04d9bb09a58a249cc8662885746530cdd270c22d8d8fad`, matching its evidence record. The previous failure and run-log entry are consistent with the reviewed commit and subject.

The incremental changes are confined to the declared Eigen output and its own research records. Production solver behavior is unchanged. The five-method standard and generalised coverage required by A1 remains intact. No existing test assertion was weakened, and I found no new dependency, layer or engine-invariant violation.

The brief identifies stale Eigen, Krylov and Factor evidence. Fresh verification remains necessary before resealing and gluing. I excluded the unrecorded host trial from this judgment.

I did not build the project or run ctest.

**Both previous blocking test defects are fixed. The sole remaining blocker is the exact-spacing assertion in the revised claim and its matching comment.**

VERDICT: return
