SUBJECT: 0b31a855fedfcceb2e49b53ee5c29d84ae044ba3cf19528c0ddbf299e0e7b6e9

Reviewer: codex (codex exec --sandbox read-only, reasoning effort medium; it wrote none of the node). Local paths are shortened to <repo> and <home>.

## Findings ledger

| Finding | State | Assessment |
|---|---|---|
| 1. Excessive backward error in banded and sparse LU | Fixed | Both paths retain residual checking, refinement and rejection of persistent excessive error. |
| 2. Sparse graph definition | Fixed | Structural union remains specified and tested against numerical cancellation. |
| 3. Sparse pivot threshold | Fixed | Both threshold conditions and the adjacent-double boundary regressions remain intact. |
| 4. Empty solve termination | Fixed | The validated zero-column return still precedes workspace allocation. Both regressions remain present. |
| 5. Explicit-zero ordering oracle | Fixed | The stored-zero fixture distinguishes the correct permutation from one counting the zero. |
| 6. Named-method oracle | Fixed | Explicit choice-method pairs remain independent of enumerator ordering. |
| 7. Bitwise reuse assertions | Fixed | `SameBits` compares the 64-bit representations of individual doubles. |
| 8. Backward-error claim exceeds test coverage | Fixed | The revised claim enumerates the covered square systems. Dense multiple-right-hand-side, strided and sparse reuse fixtures now independently check every claimed column. Rectangular QR is excluded from the residual bound. |
| 9. Residual oracle accepts NaN solutions | Fixed | The oracle rejects nonfinite solution components and residuals before comparisons. The identity regression checks zero, positive infinity for NaN and infinity inputs, and the independently calculated error of \(1/3\). |
| 10. Unpadded dense LU rejection oracle | Fixed | The regression independently checks method selection, automatic factorisation failure and explicitly requested LU factorisation failure. A later solve failure cannot satisfy these assertions. |

## Blocking findings

None. The incremental changes close all three outstanding findings without introducing a blocking defect.

## Non-blocking observations

Paths below are relative to `kernels/algebra/direct/`.

- `tests/direct_solve_test.cc:588–592` uses a nonfatal `EXPECT_TRUE(s.ok())` before dereferencing `s`. Guard the dereference on failure to preserve useful diagnostics if structure analysis regresses. The existing assertion already fails the test in that scenario.
- `tests/direct_solve_test.cc:368` describes the strided operands as \(4\times2\). Both views are \(6\times2\). The actual layouts, extraction loops and new backward-error bounds use the correct dimensions.
- The rectangular-residual documentation and refinement-call-count observations from review 2 are resolved. The refinement test independently requires four calls for the halving solver and one for the exact solver.
- Work accounting remains outstanding for eventual R10 integration, including residual products and refinement solves. A1 contains no separate work-counter requirement.

## Scope and evidence

I reviewed the generated brief, A1, both commit messages, the committed diff from `c46ece4a2135` through `f9c1876e49fe`, the relevant implementation and tests, and the node records.

The changes stay within the declared output and the node's research records. No production implementation changed, no existing test was weakened, and the layer and vendor boundaries remain intact.

The previous failed review is preserved. Its committed report matches the SHA-256 recorded in `EVD-DIRECT-REVIEW-2`.

`CLM-DIRECT-SOLVES` remains proposed with no attached evidence. The remote CPU round and required integration results covering `kernels` and `kernels/algebra` remain unverified at this commit. Acceptance of this review does not establish those results or complete the node's glue requirements.

I did not build the project or run tests.

VERDICT: accept
