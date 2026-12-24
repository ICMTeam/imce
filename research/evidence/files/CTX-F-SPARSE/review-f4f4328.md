SUBJECT: 1e0ba125a7a869e9e092ef507177c59646f7e6669fa448f621b60c3ea79d4822

Reviewer: codex (codex exec --sandbox read-only, reasoning effort medium; it wrote none of the node). Local paths are shortened to <repo> and <home>.

## Findings ledger

| Previous finding | State | Assessment |
|---|---|---|
| 1. Factory aliasing | Fixed | All three factories reject identical structural arrays before moving them. Regression coverage added. |
| 2. `ToDense` overlap | Fixed | All three storage spans are checked before writing. The regression verifies preservation. |
| 3. Signed overflow | Fixed | Sorting no longer allocates extent-sized scratch arrays. Compressed allocation checks the offset count before addition. |
| 4. Product bound | Open | The header and interface are corrected, but the device claim still states a false inequality. |
| 5. Unit diagonal | Open | The pivot load is guarded and the header clarifies the conventions. The A1 claim still overstates them. |
| 6. Truncated exact comparisons | Fixed | `ExactOf` rejects fractional, nonfinite and out-of-range components before conversion. |
| 7. Dependent copy expectations | Fixed | CSC and COO expectations are hand-stated, including duplicate entries. |
| 8. Convention and refusal coverage | Open | Several outputs remain unchecked, and finite-output and short-output coverage was removed. |
| 9. Diagonal dominance | Open | Strict dominance is now established. The new, stronger half-row claim is false. |
| 10. Empty-provider check | Fixed | JSON type and length are checked explicitly. The `provider_off` mutant covers the original failure. |
| Non-blocking cuSPARSE discrepancy | Open | Deferred explicitly. The recorded scope still assigns the provider to this node. |
| Non-blocking complex division overflow | Open | The applicability conditions now explicitly exclude the intermediate overflow. |
| Non-blocking CMake comment | Fixed | The comment names the actual test support header. |

**New finding:** The empty-row regression is omitted from the reported worst error ratios.

## Blocking findings

Paths below are relative to `foundation/sparse/` unless otherwise indicated.

### 1. A2 — The device claim still states a false product bound

`research/claims/CLM-SPARSE-DEVICE.yaml:10–13`

The claim defines `y_r` as the output on entry but retains `|y_hat_r - y_r|` on the left-hand side.

For a float matrix with one empty row, initial `y=1` and `beta=0`, the computed result is zero. The claimed inequality requires `1 <= 0`. All stated applicability conditions hold.

**Fix:** Replace the left-hand side with `|y_hat_r - (alpha sum_j a_rj x_j + beta y_r)|`, matching `sparse_blas.h:42–49`, `research/interfaces/sparse.json:51` and the independent reference in `tests/device_parity_test.cc:187–190`.

### 2. A1 — The claim still misstates triangular solve conventions

`research/claims/CLM-SPARSE-FORMATS-BLAS.yaml:18–21`, `include/imce/foundation/sparse/sparse_blas.h:825–839`

The claim applies the Reference BLAS zero-factor conventions to the listed routines collectively. It also describes a missing stored diagonal as a refusal without restricting that statement to non-unit solves.

A unit triangular solve with `alpha=0` and a NaN right-hand side evaluates `0 * NaN`. A missing stored diagonal is accepted in unit mode, as `tests/sparse_blas_test.cc:443–451` explicitly demonstrates.

**Fix:** Restrict the alpha/beta conventions to `SparseMv` and `SparseMm` in the claim. Qualify the missing-diagonal refusal with `SparseDiagonal::kNonUnit`.

### 3. A1 — Convention tests lost their finite-output checks

`tests/sparse_blas_test.cc:160–166,296–306`, `research/claims/CLM-SPARSE-FORMATS-BLAS.yaml:29–32`

The new NaN cases replace the previous finite-output checks. Every output element and both product inputs are now poisoned in these calls.

An implementation that evaluates the entire product despite `alpha=0, beta=1`, propagating NaN into every output element, passes both new checks. The removed finite checks would have caught that regression. For complex values, self-inequality also permits corruption of the other component.

**Fix:** Retain both finite and NaN cases. Verify every finite component against hand-stated values and verify preservation of the NaN cases componentwise. Reword the claim so preserved NaNs are distinguished from NaNs in ignored operands.

### 4. A1 — Refusal coverage remains weaker than the claim

`tests/sparse_blas_test.cc:453–458,476–479,500–504,551–575`, `tests/conversions_test.cc:320–324,404–410`, `research/claims/CLM-SPARSE-FORMATS-BLAS.yaml:32–36`

The claim now explicitly promises unchanged output after **each** refusal. Several calls still lack that check.

| Refusal | Missing coverage |
|---|---|
| Upper solve missing a diagonal | No immediate preservation check. |
| Wrong triangular output length | The previous `short_x` case was replaced by `short_b`. |
| SpMV with `x` as the incorrectly sized output | Only `y` is checked. |
| SpMM with `square` as both operands | No preservation check. The array starts at zero. |
| Mixed-space triangular solve | The actual output `host_x` is never checked. |
| `ToDense` with the original wrong shape or device output | Only status is checked. |

For example, clearing `square` before returning `kInvalidArgument`, or overwriting `host_x` before returning `kMemoryAccess`, passes the corresponding tests. Removing the solve's output-length validation also escapes the revised triangular refusal cases.

**Fix:** Restore the short-output test alongside the short-input test. Initialize every writable operand with distinguishable nonzero values and compare its complete contents immediately after each refusal, including device-backed outputs.

### 5. A2 — The strict-row half bound is false for the committed seed

`tests/device_parity_test.cc:379–385,507–509`, `research/claims/CLM-SPARSE-DEVICE.yaml:20–22`

The claim promises strict-entry moduli summing to at most `1/2`. The test accepts `0.5 + 1e-6`.

Independently evaluating the generator arithmetic for seed 33, the real float lower-unit matrix, zero-based row 16, gives these scaled magnitudes:

- `0.24691154062747955`
- `0.22578705847263336`
- `0.027301404625177383`

Their sum is `0.5000000037252903`. The matrix is strictly diagonally dominant, but the stronger claim fails.

**Fix:** Either scale with sufficient rounding margin and assert `strict <= 0.5L`, or state the actual tested limit in the claim and generator documentation. Retain the independent strict-dominance assertion.

### 6. A2 — The new regression is excluded from reported worst ratios

`tests/device_parity_test.cc:255–276`, `research/claims/CLM-SPARSE-DEVICE.yaml:22–27`

The empty-row regression checks each result against its bound but never updates `worst` or `agreement`. The printed maxima therefore omit a case explicitly included in the claim.

For the new float case, the error-to-bound ratio is approximately `0.1111`. A larger ratio in this case than in the preceding random cases would go unreported.

**Fix:** Include the regression in the same error and host-device agreement accumulation as the other products, or explicitly limit the reported maxima to the random cases in both the output and claim.

## Non-blocking findings

- **cuSPARSE remains deferred.** ADR 0016 and the capability scope still assign it to this node. The stated reason for deferral explains the scheduling decision. A1 and A2 do not explicitly require that provider.
- **Complex division remains susceptible to intermediate overflow.** `include/imce/foundation/sparse/sparse_blas.h:211–215` still forms the squared denominator directly. The revised bound explicitly excludes this situation.

## Review coverage

The generated brief matches HEAD `f4f4328b4400` and the requested subject. I reviewed the incremental commit, its message, all 18 changed paths, and the previous review record. The recorded review source matches its SHA-256 digest.

Changes remain within the declared outputs and node-owned records. The layer rules and engine invariants are preserved. The test coverage regressions are identified above.

Both claims remain proposed. The full evidence round was unavailable in the committed records, and the current GCC debug log was still unpinned. I did not build the project or run ctest.

VERDICT: return
