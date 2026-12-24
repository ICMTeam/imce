SUBJECT: 925944d1a728e5e25edc454967ae3baba320394e813c463aee59aa7d8d5cae12

Reviewer: codex (codex exec --sandbox read-only, reasoning effort medium; it wrote none of the node). Local paths are shortened to <repo> and <home>.

## Findings ledger

| Previous finding | State | Assessment |
|---|---|---|
| 1. Factory aliasing | Fixed | All three factories retain their structural-array alias checks and regression coverage. |
| 2. `ToDense` overlap | Fixed | All three storage spans remain checked before writing. |
| 3. Signed overflow | Fixed | The allocation guards and revised sorting strategy remain intact. |
| 4. Product bound | Fixed | The A2 claim now measures error against the complete mathematical product. |
| 5. Unit diagonal | Fixed | The A1 claim correctly distinguishes unit and non-unit solves and restricts the zero-factor conventions to the products. |
| 6. Truncated exact comparisons | Fixed | `ExactOf` retains its range, finiteness and integrality checks. |
| 7. Dependent copy expectations | Fixed | CSC and COO expectations remain independently specified. |
| 8a. Convention coverage | Fixed | Both products now have finite and componentwise NaN preservation checks. |
| 8b. Refusal coverage | Open | The missing cases were restored, but two device `ToDense` refusals share a single preservation check. |
| 9. Diagonal dominance | Fixed | Scaling to 0.49 provides rounding margin. The test independently enforces strict dominance and the exact half-row limit. |
| 10. Empty-provider check | Fixed | Explicit JSON type and length checks and the `provider_off` mutant remain intact. |
| Empty-row worst ratios | Fixed | The regression contributes to both error and host-device agreement maxima. |
| Non-blocking cuSPARSE discrepancy | Open | The provider remains explicitly deferred. |
| Non-blocking complex division overflow | Open | The bound continues to exclude intermediate overflow. |
| Non-blocking CMake comment | Fixed | The comment still identifies the correct support header. |

**New finding:** The revised A1 claim incorrectly describes the expected values used by the NaN-poisoned triangular solve tests as hand-stated.

## Blocking findings

### 1. A1 — Device output preservation is checked only after two refusals

`foundation/sparse/tests/conversions_test.cc:418–425`  
`research/claims/CLM-SPARSE-FORMATS-BLAS.yaml:36–40`

The test initializes `dense` to 3, calls `ToDense(host, dense->view())`, then calls `ToDense(*csr, dense->view())` on the same buffer. It fetches and checks the contents only after the second refusal.

The claim promises unchanged output after **each** refusal.

**Failing scenario:** A defective device-output refusal path negates the output elements before returning `kMemoryAccess`. The first call changes 3 to −3, and the second restores 3. Both status checks and the final contents check pass, despite both calls violating the contract.

**Fix:** Fetch and compare every element immediately after the first `ToDense` refusal and retain the existing check after the second. A shared assertion helper would avoid duplication.

### 2. A1 — The revised claim misidentifies the triangular solve reference

`research/claims/CLM-SPARSE-FORMATS-BLAS.yaml:31–34`  
`foundation/sparse/tests/sparse_blas_test.cc:398–445`

The revised claim includes the poisoned opposite triangle and unit diagonal among the NaN cases whose finite results are compared with hand-stated values.

`TriangularSolveIsExact` instead generates the expected solution with `RandomVector<T>(g, n)` at line 410, constructs the right-hand side using independent exact arithmetic, and compares the computed solution against that generated vector at lines 443–445.

**Failing scenario:** The order-40 unit-diagonal case uses a generated solution and a poisoned stored diagonal. There is no hand-stated expected solution for that case, although the revised claim says there is.

The generated reference is independent and appropriate. The defect is in the claim's description of the evidence.

**Fix:** Restrict “hand-stated values” to the SpMV and SpMM convention examples. Describe the poisoned triangular solves as checked against independently generated exact solutions with right-hand sides constructed in Gaussian-integer arithmetic.

## Non-blocking findings

- **cuSPARSE remains deferred.** ADR 0016 and the capability scope still assign the optional provider to this node. Neither acceptance item explicitly requires that provider.
- **Complex division retains its intermediate-overflow limitation.** `foundation/sparse/include/imce/foundation/sparse/sparse_blas.h:211–215` forms the squared denominator directly. The stated applicability conditions exclude this case.

## Review coverage

The generated brief matches HEAD `e7001cf0d7e2` and the requested review subject. I reviewed the incremental commit, its message, all eight changed paths, the affected implementation and test helpers, and the previous review record. The recorded report matches its SHA-256 digest and failing verdict.

The changes stay within the declared outputs and node-owned records. I found no new layer or engine-invariant violation and no additional test weakening in the incremental diff.

Both claims remain proposed. The committed records contain the two previous failing reviews. The current GCC debug log remains unpinned, and the reported local CPU, CUDA and clang-tidy results are not independently established by committed evidence. I did not build the project or run ctest.

VERDICT: return
