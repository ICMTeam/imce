SUBJECT: fae2a1a12adc79b6164ec9684d19652c1dee6aa329a4e91dc8fa82ccc66ef284

Reviewer: codex (codex exec --sandbox read-only, reasoning effort high; it wrote none of the node). Local paths are shortened to <repo> and <home>.

## Blocking findings

Paths below are relative to `foundation/linalg/banded/` unless otherwise indicated.

1. **The cyclic solver can return success with an incorrect solution for the identity matrix.** `include/imce/foundation/linalg/cyclic_tridiagonal.h:108–115`. Set `M = 2^55`, `lower = [0,-M]`, `diagonal = [1,1]`, `upper = [0,M]` and `rhs = [1,1]`. The coincident off-diagonal coefficients cancel exactly. The numerator nevertheless evaluates `(1-M)+M` as zero, returning `[1,0]` with OK status. Line 74 similarly reports a zero pivot for the one-row coefficients `[M,1,-M]`. Combine coincident coefficients before elimination for two rows, use cancellation-safe summation for one row, and add exact regressions in both spaces.

2. **The banded workspace does not contain the promised multipliers.** `include/imce/foundation/linalg/banded.h:111–116,143–144`. For `[[4,1],[2,5]]`, the multiplier is `0.5`, but its workspace position retains `2`. Store the multiplier below the diagonal and test the workspace, or remove that output guarantee from the public contract.

3. **The large-batch coverage and direct device comparison are weaker than claimed.** `tests/batched_tridiagonal_test.cc:159–162,370` and `research/claims/CLM-BANDED-SOLVES.yaml:17–25`. The 6,400-system case runs only with stride 1 and exact workspace. The direct host/device comparison also normalizes the entire batch together. In `s5_n1`, an error of `1e-14` in the second solution passes at approximately `4.8e-14` globally despite exceeding `4.7e-13` for that system. Exercise both strides and workspace sizes for the large batch and compare host/device solutions per system.

4. **The malformed batch test cannot detect removal of the divisibility check.** `tests/batched_tridiagonal_test.cc:288`. With seven diagonal entries and two systems, the implementation computes `off = 5`. The fixture supplies four lower, upper and workspace entries, so it still returns `kShape` without checking divisibility. Add `(2,5,7,5,7,5)` to isolate that check.

5. **The bitwise preservation claim excludes actual test calls.** `tests/block_tridiagonal_test.cc:193–196`, `tests/cyclic_tridiagonal_test.cc:207–210`, `tests/batched_tridiagonal_test.cc:264–267`, and `research/claims/CLM-BANDED-SOLVES.yaml:49–51`. These shared-coefficient calls inspect only the solution. A solver that overwrites the shared coefficient after solving passes. Compare both coefficient buffers bitwise after each call. Also compare snapshots immediately after each mixed-space refusal in all four test files, since the current paired calls permit a later write to conceal an earlier one.

6. **Several claimed numerical failure cases lack corresponding checks.** `tests/block_tridiagonal_test.cc:147–165`, `tests/batched_tridiagonal_test.cc:209–237`, `tests/cyclic_tridiagonal_test.cc:152–177`, and `research/claims/CLM-BANDED-SOLVES.yaml:45–55`. The block and batch zero-pivot fixtures are singular, so they cannot establish refusal of a regular matrix such as `[[0,1],[1,0]]`. The batch lacks a NaN RHS case. The cyclic tests omit a nonfinite final denominator with usable leading pivots, such as diagonal `[1,+inf]` with zero off-diagonals. Add these cases in both spaces or narrow the claims.

7. **The banded tests overstate what they observe.** `tests/banded_test.cc:127–158` and `research/claims/CLM-BANDED-SOLVES.yaml:33–35`. Copying both padding NaNs into unused workspace slots still passes the unread-padding test. The fill-in fixture also solves exactly without pivoting. Verify the relevant workspace entries and distinguish the padding's lack of numerical influence from an actual no-read check, or narrow the stated test conclusions.

## Non-blocking findings

- `include/imce/foundation/linalg/cyclic_tridiagonal.h:162–163` contains an incorrect overflow argument. The addition can overflow signed `extent_t` for enormous synthetic extents, although such a valid double allocation is impossible in the stated environments. Use checked addition.
- `tests/banded_test.cc:231–244` exercises overflow of band storage before workspace multiplication. An additional case with `n = 2^31`, `kl = n-1`, `ku = 1` isolates workspace overflow.
- `research/claims/CLM-BANDED-SOLVES.yaml:19` should distinguish the maximum tested lower bandwidth of four from the maximum upper bandwidth of three.

The committed changes stay within the owned output and node records. No existing test was weakened. The reference generator is independent, and my separate exact-arithmetic check of the committed fixtures found all 998 solution components within half an ulp of their exact values. The layer boundaries and CUDA test registration check out by inspection. I did not build the project or run ctest. The pending evidence round is outside this verdict.

VERDICT: return
