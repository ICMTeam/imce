SUBJECT: fd6e56429045981493c0c0f7ddac372aba18407f63ea5f1678730d27b014ed2d

Reviewer: codex (codex exec --sandbox read-only, reasoning effort medium; it wrote none of the node). Local paths are shortened to <repo> and <home>.

## Findings ledger

| Previous finding | State | Assessment |
|---|---|---|
| 1. Stale sparse transpose | Fixed | The operator owns independent CSR copies. The regression modifies the caller’s matrix through a valid view. |
| 2. Failed diagonal probe | Fixed | Direct probing retains its staged result and second-application failure regression. |
| 3. Output aliasing | Fixed | Recursive checks remain for externally accessible matrix storage. Sparse storage is now private. |
| 4. Late nested scalar refusal | Fixed | Recursive validation precedes execution. A remaining false refusal is described in finding 12. |
| 5. In-domain backward stability | Withdrawn | The binding decision of 2026-12-27 explicitly excludes the intermediate-overflow counterexample. The claim and header reflect that decision. |
| 6. Misaligned block diagonal | Fixed | Whole-operator probing remains in place. The two-row identity now also receives the common operator checks. |
| 7. Host/device numerical inputs | Fixed | The per-space generator initialization remains intact. |
| 8. Refusal coverage | Fixed | The previously added refusal cases remain covered. |
| 9. Product validation rejects a valid orientation | Fixed | Validation follows the actual inner and outer factors in each orientation. Both factor orders have success and refusal regressions. |
| 10. Failed probing through composites | Fixed | Sum and aligned-block diagonals are staged until all operand diagonals succeed. |
| 11. Missing public methods | Fixed | Both methods appear in the interface record and required inventory. Missing-method and unknown-method mutations are registered. |

## Blocking findings

Header paths below are relative to `kernels/algebra/operator/include/imce/kernels/algebra/`. Test paths are relative to `kernels/algebra/operator/`.

### 12. Recursive scale validation rejects operands that execution skips

`linear_operator.h:396–405,443–459` and `composite_operators.h:185–204,294–304,572–583`.

`Apply()` bypasses derived-scalar validation for zero scale and empty extents. Recursive `CheckScale()` does not reproduce those shortcuts. Consequently, a composite can reject an application even though every scalar its execution would actually form is valid.

For float, take:

- `A` and `B` of shape `1 × 0`.
- `L = 2A + B`.
- `R` of shape `0 × 1`.
- `P = L R`, `alpha = 2^60`, `beta = 0`, `x = [1]`, `y = [7]`.

The exact product is the zero matrix. The inner application has an empty output. The outer application has an empty inner extent, so it should set `y = [0]` without evaluating either term of `L`.

Instead, `ProductOperator::ScaleChecked` calls `L.CheckScale(kNo, 2^60)`. The sum checks `2^61` and returns `kInvalidArgument`. No arithmetic overflow or underflow is involved.

There is a related zero-coefficient case. A sum can pass scale zero to a product, whose recursive validation still checks its inner factor with scale one, even though the product’s `Apply()` would skip that factor entirely.

**Fix:** After checking the supplied scalar itself, make `CheckScale()` honor the same zero-scale and empty-extent shortcuts as `Apply()` before descending into operands. Add independent regressions for empty product dimensions and zero-weight nested products, including transposed execution and callback counts.

### 13. The interface record promises unchanged output for every diagonal failure

`research/interfaces/operator.json:46`, `linear_operator.h:61–69,438–440`, `composite_operators.h:370–377`, and `matrix_operators.h:426–431`.

The new interface record says that `d` is unchanged whenever a diagonal fails. The implementation and public header provide a narrower guarantee covering callback and probing failures.

For example, a shifted operator first writes its operand’s diagonal directly into `d`. If the subsequent device launch adding the shift fails, the method returns failure with the operand’s diagonal already stored. A device completion failure following a direct diagonal write likewise provides no rollback.

The new staging of sums and blocks fixes finding 10, but does not establish this broader interface guarantee.

**Fix:** Restrict the interface record to the documented callback and probing failure guarantee. Alternatively, implement and test the broader failure guarantee throughout the interface.

### 14. Composite failure regressions do not establish unchanged callback status

`research/claims/CLM-LINOP-OPERATORS.yaml:39–42`, `tests/composite_operators_test.cc:367–397`, and `tests/matrix_operators_test.cc:293–319`.

The claim says the failing callback’s `Status` is returned unchanged, including through composite diagonal failures. The new composite regression checks only `ErrorCode::kProvider`. It never checks the callback’s message, `"cannot apply"`.

A change that replaces the callback’s status with `Status(kProvider, "composite failed")` would pass both new composite assertions while violating the claim. The direct second-probe regression has the same gap for `"second application failed"`.

The new composite callback also fails on its first application. The implementer’s account says it fails on its second probe, which the committed test does not exercise.

**Fix:** Capture each returned status and compare both its code and message. Use a counting callback that succeeds on its first application and fails on its second for each composite, reset its state between cases, and retain the complete sentinel-output comparisons.

## Non-blocking observations

- `tests/matrix_operators_test.cc:352–379` checks ordinary and transpose application after caller mutation. It does not explicitly check conjugate transpose in that regression, despite the implementer’s description. The general helper covers all three orientations, and both transpose forms share the same implementation for real scalars.
- The interface inventory and generated probe now enforce the seven named methods. The inventory is maintained manually, so a future public method added only to the class would require a corresponding inventory update.
- The incremental node changes stay within the declared outputs and node records. The additional changes from the merged main branch were excluded as requested. I found no layer or vendor-boundary violation, weakening of the independent numerical references, or unjustified removal of prior tests.
- The previous failed review record names the supplied reviewed commit and subject. Its report’s SHA-256 matches the recorded digest.
- The current claim parses successfully and remains proposed with an empty evidence list at the reviewed commit. The pending CPU and CUDA execution outcomes are unverified here.

Reviewed the committed changes from `79df5e767ca6` through `78151a74ab72`, the commit messages, the generated brief, the applicable records and the relevant foundation contracts. I did not build the project or run ctest.

VERDICT: return
