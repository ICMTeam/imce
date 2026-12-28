SUBJECT: 5517a9f8ba852f70652a431ea7450633acc5f003848eeb62cabe74b5cedf7ab4

Reviewer: codex (codex exec --sandbox read-only, reasoning effort high; it wrote none of the node). Local paths are shortened to <repo> and <home>.

## Blocking findings

Paths below are relative to `kernels/algebra/direct/`, with public headers under `include/imce/kernels/algebra/`.

1. **Banded and sparse LU can return success with a large backward error.** `src/direct_solve.cc:235–259,426–438`, `src/sparse_direct.cc:446–479,614–627`, `research/claims/CLM-DIRECT-SOLVES.yaml:66–68`.

   Take the order-55 matrix with unit diagonal, −1 everywhere below the diagonal, 1 throughout the last column and zero elsewhere. Let the right-hand side contain 54 ones followed by zero. Both pivot rules retain the diagonal, and minimum degree gives the natural ordering. The last column of U grows to \(2^{54}\). Forward substitution rounds its final value \(2^{54}-1\) to \(2^{54}\). Back substitution returns \(e_{55}\), whose residual has infinity norm 1 and relative normwise backward error \(1/56\). All inputs and intermediates are within range. The default sparse path accepts this result. The dense automatic path does too when the matrix is extended by a block-diagonal identity to order 150, making banded LU cheaper under the stated model.

   Detect excessive growth or unacceptable backward error, then use a stable fallback, refinement or `kNumerical`. Add independent residual regressions for both paths, including automatic selection.

2. **The sparse ordering differs from the graph defined in the header and claim.** `sparse_direct.h:13–17`, `src/sparse_direct.cc:79–95`, `research/claims/CLM-DIRECT-SOLVES.yaml:20–21`.

   For \(A=[[2,1,0],[-1,2,0],[0,0,2]]\), the defined pattern of \(A+A^T\) has no off-diagonal entries. Minimum degree should return `[0,1,2]`. `GraphOf` takes the union of the two patterns and returns `[2,0,1]`.

   Either implement the stated numerical-sum pattern or explicitly define the intended structural union in the header and claim. Add a cancellation regression that distinguishes them.

3. **The sparse pivot claim omits the singular threshold.** `src/sparse_direct.cc:407–418`, `tests/sparse_direct_test.cc:237–242`, `research/claims/CLM-DIRECT-SOLVES.yaml:26–28`.

   Force sparse LU with natural ordering and \(t=2^{-500}\) on \(A=[[2^{-52},1],[1,1]]\). The first diagonal exceeds \(t\mu\) but equals \(nus=2^{-52}\). The implementation correctly selects row 1 under the header's rule. The claim and the test's assertion that the smallest threshold keeps any nonzero diagonal imply row 0.

   State both pivot conditions in the claim and correct the test description. Test equality at the singular threshold and an admissible diagonal immediately above it.

4. **A valid empty solve can terminate the process.** `src/direct_solve.cc:520–532`.

   With the native CPU provider, factor an `index_t::max()` × 0 matrix, then solve with a right-hand side of the same shape and a 0 × 0 output. These are valid empty views and QR has no reflectors. The solve nevertheless constructs a vector of `index_t::max()` doubles, exceeding `vector<double>::max_size()`. The resulting length error terminates through `noexcept`. This is a deterministic size failure requiring no input allocation.

   Return success after the operand checks when the number of right-hand sides is zero. Add the empty-view regression and check representability before constructing any required workspace.

5. **The explicit-zero ordering test cannot detect its stated defect.** `tests/sparse_direct_test.cc:117–126`.

   Counting the stored zero at `(0,2)` as an edge produces two disjoint edges, `(0,2)` and `(1,3)`. Minimum degree still returns `[0,2,1,3]`, exactly the asserted permutation. Removing the zero filtering from ordering therefore passes this test.

   Store the zero at `(0,1)` instead. Ignoring it gives the existing expected permutation, while counting it makes isolated vertex 2 go first. Retain the one-sided nonzero check.

6. **The named-method oracle repeats the implementation's mapping.** `tests/direct_solve_test.cc:255–267`, `src/direct_solve.cc:357–359`.

   Both derive the method by subtracting one from the `DirectChoice` ordinal. Interchanging the declaration order of `DirectChoice::kBanded` and `kLu` would silently exchange the named algorithms while these assertions continued to pass. Both methods solve the chosen square fixtures and refuse the rectangular ones.

   Use independent explicit `(DirectChoice, DirectMethod)` pairs for every named method. Retain the solution checks.

7. **The reuse assertions are weaker than the bitwise claim.** `tests/direct_solve_test.cc:334–348`, `tests/sparse_direct_test.cc:269–283`, `research/claims/CLM-DIRECT-SOLVES.yaml:41–43`.

   `EXPECT_EQ` on vectors of doubles compares numerical values. Corresponding `+0.0` and `-0.0` pass despite different representations. The dense fixture includes exact solution components equal to zero.

   Compare each representation with `std::bit_cast<std::uint64_t>` or compare the initialized element bytes. Alternatively, describe the tested property as exact numerical equality and retain the existing assertions.

## Non-blocking observations

- `sparse_direct.h:26–30` understates the elimination-graph work. At `src/sparse_direct.cc:130–136`, each set union scans the remaining neighbour list of the adjacent vertex. Eliminating the leaves of a star repeatedly scans the centre's shrinking list, taking quadratic graph work for linear Cholesky arithmetic. Correct the complexity description.
- `direct_solve.h:8` says analysis reads the matrix once. `src/direct_solve.cc:94–108` performs a bandwidth scan followed by a separate square-property scan.
- `src/direct_solve.cc:511–549` and `src/sparse_direct.cc:630–665` expose no work accounting. Before engine integration, reconcile reusable solves and failed factorisation attempts with R10 and the existing `AlgebraWork` convention. A1 contains no separate work-counter requirement.
- Host-only double precision, factor reuse across right-hand sides, and keeping the existing one-shot `SolveDense` interface unchanged are reasonable interpretations of A1.
- The committed changes stay within the declared output and node records. No existing test was weakened. The integer solution references, rational condition-number calculations and hand-derived fill counts are independent of the implementation. Layer and vendor boundaries are respected.
- The claim remains proposed with no attached evidence at `04c004d5b6a4`. The announced CPU round and required integration results remain unverified. I reviewed the committed diff, brief, code, tests and records without building or running tests.

VERDICT: return
