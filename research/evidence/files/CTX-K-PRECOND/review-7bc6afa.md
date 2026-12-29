SUBJECT: 5b33dfd2bbb35dfd92b5a263dfaa7880c3ccdae5ee1a42d47670cd5210d0877b

Reviewer: codex (codex exec --sandbox read-only, reasoning effort high; it wrote none of the node). Local paths are shortened to <repo> and <home>.

## Blocking findings

Paths below are relative to `kernels/algebra/precondition/`, except for research records.

1. **Three factories dereference absent CSR offsets.** `include/imce/kernels/algebra/precondition.h:910,929–930`, `incomplete_factorization.h:354`, `approximate_inverse.h:153,325`. A default-constructed or moved-from `CsrMatrix<double>` is a valid square host matrix of order zero with no offsets, explicitly supported by `foundation/sparse/include/imce/foundation/sparse/sparse_formats.h:40–42`. `MakeSsor`, `MakeIlu0` and `MakeSparseApproximateInverse` read `offsets[0]`, causing undefined behavior. Normalize empty CSR storage to a single zero offset in `Raw`, or handle the empty case explicitly. Test all factories on both representations of an empty matrix, including successful reports and empty applications.

2. **Chebyshev loses the underlying operator's memory-overlap protection.** `include/imce/kernels/algebra/chebyshev.h:79,141–142,171`. For degree two over a dense operator viewing `diag(1,2)`, give `Apply` an output view into the first column of that matrix. The inherited `SharesMemoryChecked` returns false, so the call succeeds and overwrites the matrix that subsequent applications read. `Diagonal` and Krylov's preconditioner overlap check have the same exposure. Override `SharesMemoryChecked` to delegate to the underlying operator when it is used. Test both output operations and the Krylov refusal with unchanged storage.

3. **Chebyshev omits recursive scalar validation.** `include/imce/kernels/algebra/chebyshev.h:121–145`. In double, construct `A = 2(2^500 B + 0B) + 0B` with `B = 2^-500 I`, using sum operators. All supplied coefficients are in domain. A degree-two Chebyshev application calls `A` with scale `-1`, which requires the prohibited nested scale `-2^501`. Chebyshev's inherited `CheckScale` nevertheless succeeds. Consequently, applying the composite `I + M` can write the identity contribution to `y` before returning `kInvalidArgument` from `M`. This violates `linear_operator.h:49–52`. Override `ScaleChecked` to propagate `a_->CheckScale(Transpose::kNo, T{-1})` for applications that use the operator. Test the composite refusal before any output changes.

4. **The ILUT decision-margin claim is false and its checker is weaker than stated.** `tests/references/precondition_cases.py:44–51,179–184,223–229,329–333,367–370`, `research/claims/CLM-PRECOND-METHODS.yaml:46–48`. There are two exact ties at the selection cut. Besides F1 row 0, F4 row 1 with `tau=1/8, p=1` drops its multiplier `-1/6` against `sqrt(28)/8`, leaving unchanged upper entries `-1` at columns 2 and 4. Both survive the threshold and tie for the single slot. The checker permits arbitrary numbers of such ties. Also, `far` applies 1.02 to squared magnitudes, allowing magnitude ratios as small as `sqrt(1.02)`. Enumerate and assert the actual tie locations, correct the claim, and use `MARGIN**2` for squared comparisons if claiming a 1.02 magnitude margin.

5. **The symmetry check uses the computed matrix to set its tolerance.** `tests/precondition_test_support.h:168–177`, `tests/fixtures_test.cc:170–171`, `research/claims/CLM-PRECOND-METHODS.yaml:32–42`. The claim uses the same reference-based bound for symmetry and entrywise agreement. For float F2 Jacobi, a computed maximum of `0.25 + 2^-19` and opposite entries `2^-18` and `-2^-36` satisfy entrywise agreement and pass the current symmetry check, although their difference exceeds the claimed `2^-18` bound. Pass the independently computed reference maximum into `ExpectSymmetric`.

6. **The null-report checks cover only one scenario per factory.** `tests/failures_test.cc:75–197`, `research/claims/CLM-PRECOND-METHODS.yaml:49–55`. For example, an ILU(0) implementation returning a different status for a missing diagonal only when `report == nullptr` would pass. The ILUT null-report call also changes the fill option. Repeat every listed failure with identical matrix and options and a null report, comparing its status with the reported call, or narrow the claim.

7. **The ownership test does not establish unchanged application.** `tests/fixtures_test.cc:295–309`, `research/claims/CLM-PRECOND-METHODS.yaml:45–46`. A preconditioner whose output changes by one representable step after the source matrix is overwritten can still pass `ExpectMatches`. Capture the applied matrix before overwriting and compare its bits afterward, retaining the independent reference check.

8. **P2 is incorrectly described as upwind convection.** `tests/iterations_test.cc:15–16,74–79`, `research/claims/CLM-PRECOND-METHODS.yaml:73–75`. The added stencil is `(-1/2, 0, +1/2)`, the centered first difference. A first-order upwind contribution for positive velocity changes the diagonal and west coefficient. Relabel P2 as centered convection to preserve the measured problem and counts.

## Non-blocking observations

- The eight implementation formulas otherwise agree with their stated algorithms on inspection. The rational reference calculations are independent of IMCE, including the LDLᵀ, polynomial and normal-equation constructions.
- Add a nonsingular block with a zero leading pivot to distinguish required pivoting from an unpivoted implementation, and an asymmetric IC(0) fixture to demonstrate that upper values are ignored.
- `incomplete_factorization.h:434–438` does not provide a strict weak ordering for mixed NaN and finite candidates. This is outside the numerical blocking domain, but handling NaNs explicitly would protect the documented memory-safety guarantee.
- The iteration table agrees with the proposed claim. The long-double residual and iteration-reduction checks are independent of that measurement. No existing tests were weakened, and the committed changes respect output ownership and layering.

The brief matches HEAD `7bc6afabb6e7` and the supplied subject. The claim remains proposed with no recorded evidence, consistent with the stated review stage. I did not build the project or run tests.

VERDICT: return
