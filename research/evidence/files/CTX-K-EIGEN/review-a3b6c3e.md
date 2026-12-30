SUBJECT: d683f1c8a7716527218113cd29020681b6106bc67a5734296bf05581d25b8981

Reviewer: codex (codex exec --sandbox read-only, reasoning effort medium; it wrote none of the node). Local paths are shortened to <repo> and <home>.

## Findings ledger

| Previous finding | State | Review result |
|---|---|---|
| 1. Generalised Arnoldi missing | Fixed | The previous implementation and coverage remain intact. |
| 2. Incomplete Lanczos success and invalid locked-vector access | Fixed | The new incomplete-basis regression also checks the returned count and missing slots. |
| 3. Absolute Arnoldi pivot floor | Fixed | The scale-dependent floor and its regressions remain intact. |
| 4. LU permutation order | Fixed | The corrected substitution order and independent regression remain intact. |
| 5. Shift-and-invert ordering | Fixed | Both members are assessed before truncation. The previous counterexample is covered. |
| 6. Conjugate grouping and assessment | Open | Group construction, selection and restart ordering are corrected. The application-count regression still relies on the solver's own report. A separate conjugation defect is identified below. |
| 7. Numerical operator failure propagation | Fixed | No regression in the previously reviewed paths. |
| 8. Zero iterate classified as indefinite | Fixed | The distinct outcome and tests remain intact. |
| 9. Exact convergence decision | Fixed | The boundary and mixed-convergence tests remain intact. |
| 10. Assertions weaker than the proposed claim | Fixed | The previously identified corrections remain intact. |
| 11. Refusal snapshots and counters | Fixed | No changes to the previously reviewed checks. |
| 12. Empty imaginary matrix views | Fixed | Both zero-extent orientations remain covered. |
| Count arithmetic and default subspace | Fixed | The guards and documented exception remain intact. |
| Power-vector distance | Open, non-blocking | The indirect inner-product check remains. |
| Clustered eigenvalues | Open, non-blocking | The float fixture still lacks a separate resolution check. |
| 13. Generalised nonsymmetric accuracy statement | Fixed | The symmetric bound is restricted appropriately and the nonsymmetric bound includes the conditioning, inverse mass matrix and normalization factors. |
| 14. Claimed pair coverage and missing-slot handling | Open | The coordinate-vector and incomplete-output checks are fixed. The determinism checks still omit the wanted-eigenvalue comparison. |
| Three pseudo-random replacements | Fixed | `NewVector` now allows three replacements after a supplied start. |
| Large-float-order regression | Open, non-blocking | The invariance cap still lacks direct regression coverage. |
| Incorrect zero-iteration comment | Fixed | The comment now describes the actual start vector. |
| **New finding 15. Conjugation can erase a nonzero component** | **Open** | Recomputing the sign index after rotation can change the selected component and destroy conjugacy and normalization. |

## Blocking findings

Paths below are relative to `kernels/algebra/eigen/` unless otherwise indicated. `eigen.h` denotes `include/imce/kernels/algebra/eigen.h`.

### 6. The complex-partner regression does not independently count applications

**`tests/decisions_test.cc:373–394`, `tests/failures_test.cc:215–273`, `research/claims/CLM-EIGEN-METHODS.yaml:26–27,112–113`**

The grouping implementation addresses the previous ordering defect. `ConjugateGroups` identifies the original adjacent pairs, `SortRuns` preserves their identity, and `Kept` includes the complete boundary group.

The remaining issue is the reassessment check. `TheSecondMemberIsAssessed` passes an ordinary dense operator and checks only `run.report.operator_applications == 7`. The claimed seven applications are never observed independently.

**Failing scenario.** A partner implementation that copies the first assessment, conjugates its value and vector, and increments the report counter by two would pass this regression with only five actual applications. The independent counting fixture in `failures_test.cc` exercises Arnoldi on a real symmetric Laplacian, so it does not detect this substitution.

**Fix.** Wrap the rotation operator in an independently counting operator, as the failures fixture already does. Require both the observed count of seven and equality with the report. A selectively failing application during the second assessment would additionally verify that its failure propagates.

### 14. The determinism fixture still accepts an incorrect wanted eigenvalue

**`tests/multiplicity_test.cc:295–348`, `tests/eigen_test_support.h:599–677,731–762`, `research/claims/CLM-EIGEN-METHODS.yaml:40–51,101–103`**

`CheckPair` now establishes the residual, normalization, finiteness and sign of the first result. Bitwise equality extends those checks to the second result. The badly scaled coordinate vectors and incomplete-basis outputs are also checked adequately.

However, `CheckPair` does not compare the returned eigenvalue with the wanted eigenvalue. That comparison belongs to `CheckAll`. The proposed claim still says each returned eigenvalue is checked against the corresponding wanted exact eigenvalue.

**Failing scenario.** The determinism matrix has a unique largest eigenvalue of 9. Two identical successful calls returning the coordinate eigenvector at a diagonal entry of 5, with eigenvalue 5 and residual zero, satisfy every assertion in the determinism loop. All three methods requested the eigenvalue 9. The discrepancy of 4 exceeds the claimed bound by many orders of magnitude.

**Fix.** Replace the first call's `CheckPair` with `CheckAll` using the independently known singleton spectrum `{9}`, the requested order and factor 1. The existing bitwise comparisons suffice for the second call. Alternatively, explicitly exclude these calls from the general wanted-eigenvalue coverage statement.

### 15. Recomputing the sign index can corrupt the conjugate vector

**`eigen.h:1279–1297,1408–1419,2077–2086,2122–2136`, `research/claims/CLM-EIGEN-METHODS.yaml:21–29`**

`NormaliseComplex` selects a component, rotates the vector and rounds its components to `T`. `Conjugate` subsequently negates the imaginary components and then executes:

```cpp
q.xi[Z(SignIndex(q))] = T{0};
```

The second `SignIndex` operates on the rounded, rotated vector. Its result need not equal the original rotation index. A change of index can erase a substantial imaginary component.

This contradicts the newly explicit promise that the second vector is the exact conjugate of the first and is already normalized.

**Failing scenario.** Consider single-precision standard Arnoldi with start \(e_1\), count 2, no restarts and

\[
A=\begin{pmatrix}
17/128&-(1023/1024)^2\\
1&-17/128
\end{pmatrix}.
\]

The entries are exactly representable in float. The Arnoldi basis is the coordinate basis. The projected eigenvalues are

\[
\pm i\sqrt{(1023/1024)^2-(17/128)^2}.
\]

Writing the positive imaginary magnitude as \(c\), the eigenvector is proportional to \((17/128+ic,1)^T\). The modulus ratio is precisely the sign-selection boundary \(1023/1024\).

Following the two inverse-iteration steps with the all-ones right-hand side gives the following normalized float components before the final rotation, up to an overall sign:

\[
\begin{pmatrix}
-0.5321985483-0.4650550485i\\
-0.5321985483+0.4661042988i
\end{pmatrix}.
\]

The first modulus is approximately \(0.7067612701\), above the selection threshold \(0.7067612559\). The first component is selected.

After rotation and rounding to float, the vector is approximately

\[
p=\begin{pmatrix}
0.7067612410\\
0.0940503404-0.7011726499i
\end{pmatrix}.
\]

The new threshold is approximately \(0.7067612836\). The first component now falls below it, so `SignIndex(q)` selects the second component. The extra assignment in `Conjugate` erases its imaginary part of approximately \(0.70117\).

The resulting partner has squared norm approximately \(0.5083\), instead of 1, and is not the conjugate of the first vector. `AssessComplex(q, false)` deliberately skips normalization. A permissive absolute tolerance can therefore accept the corrupted vector.

This is an in-domain rounding-boundary example. It requires neither intermediate overflow nor underflow. The numerical trace above is derived from the formulas and float rounding, without executing the project.

**Fix.** Preserve the conjugate exactly. Remove the second sign-index lookup and zero only imaginary components that are already zero if positive-zero canonicalization is required. If the sign convention must hold on the final rounded vector, resolve the rotation-index boundary when normalizing the first member and preserve that choice for both members. Add a float regression checking exact componentwise conjugacy, normalization, sign and independently recomputed residuals at this boundary.

## Non-blocking observations

- `tests/eigen_test_support.h:756–759` still checks ordering between individual adjacent values. For two exactly tied groups \(+i,-i,+i,-i\), that check rejects the third value because it precedes the second under the individual comparator. The direct group tests cover the desired ordering, but the end-to-end checker can reject a correct result if rounding produces exact ties. Make the ordering check group-aware.
- `tests/methods_test.cc:195–201` retains the indirect power-vector proximity check.
- `tests/multiplicity_test.cc:153–195` would benefit from an explicit distinction between resolving three clustered float eigenvalues and satisfying overlapping residual-dependent bounds.
- The large-order invariance cap still lacks a focused regression.

## Scope and records

I reviewed both commit messages and the committed changes from `8c3d8a7` through `a3b6c3e823b8`, including the implementation, tests, proposed claim and previous review record. The generated brief matches the requested subject. The recorded SHA-256 of the previous review matches its committed contents.

The changes are confined to the declared output and the node's research records. I found no unrelated test weakening, layer violation or new dependency. The existing suites cover all five methods and their stated standard and generalised problem classes under A1.

The claim remains proposed. The brief identifies outstanding passing test and integration evidence. I did not treat the reported development or mutation runs as recorded passing evidence. I did not build the project or run ctest.

VERDICT: return
