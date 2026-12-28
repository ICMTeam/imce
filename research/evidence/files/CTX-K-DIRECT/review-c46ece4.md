SUBJECT: 5cd07dbefb5726368277469bdc26e465b0667b00ee36bbd2e473921609b4018a

Reviewer: codex (codex exec --sandbox read-only, reasoning effort medium; it wrote none of the node). Local paths are shortened to <repo> and <home>.

## Findings ledger

| Finding | State | Assessment |
|---|---|---|
| 1. Excessive backward error in banded and sparse LU | Fixed | Both paths check the residual, refine and reject persistent excessive error. The original growth cases have regressions. |
| 2. Sparse graph definition | Fixed | The header and claim specify structural union. The cancellation regression distinguishes it from numerical addition. |
| 3. Sparse pivot threshold | Fixed | The claim includes both conditions. Tests distinguish equality at \(2^{-52}\) from the next representable double. |
| 4. Empty solve termination | Fixed | The zero-column return precedes workspace allocation and follows operand validation. Both requested regressions are present. |
| 5. Explicit-zero ordering oracle | Fixed | The stored zero at `(0,1)` changes the permutation if incorrectly counted. |
| 6. Named-method oracle | Fixed | Explicit choice-method pairs replace the ordinal calculation. |
| 7. Bitwise reuse assertions | Fixed | `SameBits` compares each double's 64-bit representation. |
| 8. New — backward-error claim exceeds test coverage | Open | The claim includes successful solves for which the stated bound is false or unchecked. |
| 9. New — residual oracle accepts NaN solutions | Open | The independent growth regressions can accept a successful solve containing NaNs. |
| 10. New — unpadded dense LU rejection oracle | Open | The regression cannot establish which method reported the failure. |

## Blocking findings

Paths below are relative to `kernels/algebra/direct/` unless otherwise indicated.

### 8. The backward-error claim exceeds what the tests establish

`research/claims/CLM-DIRECT-SOLVES.yaml:59–61`, `tests/direct_solve_test.cc:294–321,339–360,389–402`, `tests/sparse_direct_test.cc:285–309`.

The new claim says that every solution returned successfully, dense and sparse, has a backward error evaluated in long double of at most \(10(n+1)u\).

The existing successful tall least-squares fixture is a counterexample. Its exact solution has \(\|x\|_\infty=3\), \(\|A\|_\infty=2\), \(\|b\|_\infty=5\) and \(\|r\|_\infty=3\). Consequently the claimed expression is \(3/11\), far above the bound. The implementation correctly excludes rectangular QR from this check.

Even restricted to square systems, the dense multiple-right-hand-side and strided tests and the sparse reuse tests check forward error or bitwise equality without evaluating the claimed independent backward error.

**Fix:** Restrict the claim explicitly to successful square solves and add the long-double residual assertion for every successful square fixture covered by that statement. Repeated bitwise-identical solutions can inherit the first independently checked result.

### 9. The independent backward-error oracle can report zero for a NaN solution

`tests/direct_test_support.h:235–255`, `tests/direct_solve_test.cc:576–579,632–636`, `tests/sparse_direct_test.cc:428–437`.

Consider the order-55 growth case with an implementation regression that returns success and writes a quiet NaN into one solution component. All matrix and right-hand-side inputs remain finite and in-domain.

The oracle evaluates every row against every component, including zero coefficients. Multiplication by the NaN makes every row residual NaN. `std::max(rn, std::fabs(r))` then retains its initial zero, and the final conditional returns zero. The growth tests have no independent forward-error or finiteness assertion to catch this result.

This is a defect in the test oracle. It requires no overflow or underflow in the original numerical problem.

**Fix:** Reject every nonfinite solution component before evaluating the residual, returning positive infinity from the oracle. Add a regression for the oracle using a finite identity system and a solution containing a quiet NaN. Checking the computed residuals for finiteness would also make the oracle more robust.

### 10. The unpadded growth regression does not establish dense LU rejection

`tests/direct_solve_test.cc:553–563,580–584`, `research/claims/CLM-DIRECT-SOLVES.yaml:62–65`.

`SolveGrowth` substitutes `DirectMethod::kLu` whenever `FactorDirect` fails, irrespective of the selected method. The unpadded regression inspects only the returned error code.

For example, a regression that selects an incorrect factorisation for the unpadded order-55 matrix and returns `kNumerical` passes this assertion. The test also accepts a successful factorisation followed by a numerical failure during the solve, despite its explanation attributing the report to the dense LU factorisation's reciprocal-condition check.

**Fix:** Independently assert that `ChooseDirectMethod` selects `kLu` for the unpadded matrix, then assert that automatic `FactorDirect` itself fails with `kNumerical`. A separate forced-LU assertion would directly establish the named factorisation's rejection. Remove the fabricated method on failure from the helper.

## Non-blocking observations

- The previous ordering-complexity and single-scan documentation observations are fixed.
- `include/imce/kernels/algebra/direct_solve.h:72–74` says rectangular solves have nonzero residuals. A consistent full-row-rank least-norm problem has zero exact residual. The rationale should distinguish inconsistent least squares from least norm.
- `tests/direct_solve_test.cc:612–618` obtains the expected call count from the production refinement limit. The independently calculated \(15b/16\) still establishes three effective corrections. A literal four-call assertion and an explicit one-call assertion for the exact solver would strengthen the test.
- Work accounting remains outstanding for eventual R10 integration, now including residual products and refinement solves. A1 contains no separate work-counter requirement.
- The incremental changes stay within the declared output and node records. No existing test was weakened. The layer and vendor boundaries remain intact.
- The previous failed review is preserved, and its committed report matches the recorded SHA-256. The current claim remains proposed with no attached evidence. The remote CPU round and required integration results remain unverified.

I reviewed the brief, both commit messages, the incremental diff from `04c004d5b6a4` through `c46ece4a2135`, the relevant implementation and tests, and the committed records. I did not build the project or run tests.

VERDICT: return
