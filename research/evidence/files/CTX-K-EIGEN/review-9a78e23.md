SUBJECT: 550fd9e51181152f36e924968341908aedf95b08496eceff8d338cdec09cbd19

Reviewer: codex (codex exec --sandbox read-only, reasoning effort medium; it wrote none of the node). Local paths are shortened to <repo> and <home>.

## Findings ledger

| Previous finding | State | Review result |
|---|---|---|
| 1. Generalised Arnoldi missing | Fixed | Implementation and coverage remain intact. |
| 2. Incomplete Lanczos success and invalid locked-vector access | Fixed | Completion guards and missing-slot checks remain intact. |
| 3. Absolute Arnoldi pivot floor | Fixed | Scale-dependent floor and regressions remain intact. |
| 4. LU permutation order | Fixed | Corrected substitution order and independent regression remain intact. |
| 5. Shift-and-invert ordering | Fixed | Assessment before truncation and the regression remain intact. |
| 6. Conjugate grouping and assessment | Fixed | An independent callback observes seven applications. Failure on application six checks propagation of the provider status and message. |
| 7. Numerical operator failure propagation | Fixed | Previously reviewed paths remain intact. |
| 8. Zero iterate classified as indefinite | Fixed | Distinct outcome and tests remain intact. |
| 9. Exact convergence decision | Fixed | Boundary and mixed-convergence tests remain intact. |
| 10. Assertions weaker than the proposed claim | Fixed | Previously identified corrections remain intact. |
| 11. Refusal snapshots and counters | Fixed | Previously reviewed checks remain intact. |
| 12. Empty imaginary matrix views | Fixed | Both zero-extent orientations remain covered. |
| Count arithmetic and default subspace | Fixed | Guards and documented exception remain intact. |
| Power-vector distance | Open, non-blocking | The indirect inner-product check remains. |
| Clustered eigenvalues | Open, non-blocking | The float fixture still lacks a separate resolution check. |
| 13. Generalised nonsymmetric accuracy statement | Fixed | The corrected conditioning and normalization factors remain intact. |
| 14. Claimed pair coverage and missing-slot handling | Fixed | The determinism loop now uses `CheckAll` with the independently known eigenvalue 9. |
| Three pseudo-random replacements | Fixed | The three replacements after a supplied start remain available. |
| Large-float-order regression | Open, non-blocking | The invariance cap still lacks direct regression coverage. |
| Incorrect zero-iteration comment | Fixed | The corrected explanation remains intact. |
| 15. Conjugation can erase a nonzero component | Fixed | `Conjugate` preserves every nonzero component and independently assesses the partner. The new float fixture checks exact conjugacy. |
| Ordering of exactly tied conjugate groups | Fixed | `CheckAll` compares successive group representatives. |
| **New finding 16. Complex sign selection is checked more weakly than claimed** | **Open** | The revised assertion accepts an incorrect choice of rotation component at the new regression's boundary. |

## Blocking finding

### 16. The complex sign check does not establish the claimed first qualifying component

**`kernels/algebra/eigen/tests/eigen_test_support.h:599–618`, `kernels/algebra/eigen/tests/decisions_test.cc:433–463`, `kernels/algebra/eigen/include/imce/kernels/algebra/eigen.h:80–89,1284–1303,1413–1424`, `research/claims/CLM-EIGEN-METHODS.yaml:21–25,43–49`**

The revised claim specifies two properties of complex normalization.

- Before rotation, the first component whose modulus reaches \( (1-2^{-10})M \) is selected.
- After rotation and rounding, the selected component and its predecessors satisfy the documented relaxed modulus inequalities.

`SignRule` checks the second property. It cannot establish the first. The claim says the tests check the sign rule, and the previous exact assertion has been replaced for every complex vector.

The rounding allowance is justified for the returned vector. The missing check concerns the selection that precedes rounding.

**Failing scenario.** Use the new float regression itself. The normalized components before rotation from the previous review's trace are approximately

\[
z_1=-0.5321985483-0.4650550485i,\qquad
z_2=-0.5321985483+0.4661042988i.
\]

Their modulus ratio is approximately \(0.999023457538\), above \(1023/1024=0.9990234375\). The claimed rule therefore selects component one.

Consider a regression that increases the complex selection threshold by \(2^{-22}\). It selects component two instead. Rotating by that component's conjugate phase and rounding to float gives approximately

\[
x=
\begin{pmatrix}
0.0939584970+0.7004879117i\\
0.7074521184
\end{pmatrix}.
\]

The returned modulus ratio is approximately \(0.999023490581\). This is above the original threshold and below the new upper threshold \( (1-2^{-10})(1+2^{-20}) \).

Consequently, `SignRule` passes over the first component and accepts the positive real second component. The earlier assertion would reject this vector. Rotation preserves the eigenpair to rounding accuracy, so the residual, normalization, positive-imaginary-eigenvalue and exact-conjugacy checks do not distinguish the incorrect choice.

This example uses the committed fixture's in-domain data and ordinary float rounding. It requires no intermediate overflow or underflow.

The production `SignIndex` currently makes the correct choice. The defect is in the coverage of the proposed claim and the weakening of the existing assertion.

**Fix.** Retain the rounded-output inequalities and independently test the pre-rotation selection. For example, extract the component-selection operation into an independently callable internal helper and test it with explicitly supplied complex vectors immediately above, at and below the threshold, including a case where an earlier qualifying component competes with a larger later component. Derive the expected indices independently from the supplied data. Exercise the same helper in `NormaliseComplex`.

Alternatively, preserve the stronger existing checks for the original fixtures and add a focused assertion for the independently established rotation component in the boundary fixture, where the pre-rotation choice is known for the tested environment.

## Non-blocking observations

- `tests/methods_test.cc:195–201` still uses an inner-product proximity check for the power vector. Directly measuring the smaller of the two signed vector distances would express the stated bound more clearly.
- `tests/multiplicity_test.cc:153–195` still permits overlapping residual-dependent eigenvalue bounds for the float cluster. A separate resolution assertion would demonstrate that the three values were distinguished.
- The large-order float invariance cap still lacks a focused regression.
- `tests/decisions_test.cc:439–463` could also compare the new fixture's eigenvalues directly with the independently available closed form \(\pm i\sqrt{(1023/1024)^2-(17/128)^2}\). The current fixture checks the call, conjugacy and imaginary sign.

## Scope and records

I reviewed both commit messages and the incremental committed diff from `a3b6c3e823b8` through `9a78e2331604`. The generated brief matches the requested subject. The committed review-3 report has SHA-256 `b3176bd857dcb29e9854b52df77784addc9b53802f1970a57fd90024f92f0b1b`, matching its evidence record. The record and run log preserve the previous failing verdict.

The changes are confined to the declared output and the node's research records. I found no new dependency, layer violation or engine-invariant violation. The existing suites retain coverage of all five methods and their stated standard and generalised problem classes under A1.

The claim remains proposed. Passing test and integration evidence remain outstanding in the brief. I did not count the reported development or mutation runs as recorded passing evidence. I did not build the project or run ctest.

VERDICT: return
