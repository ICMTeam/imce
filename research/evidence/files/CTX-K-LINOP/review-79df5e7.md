SUBJECT: 322ad97a0deee006889cbb5dd7993c6517d98bd3a1c18e89c3414caac1dbdc17

Reviewer: codex (codex exec --sandbox read-only, reasoning effort medium; it wrote none of the node). Local paths are shortened to <repo> and <home>.

## Findings ledger

| Previous finding | State | Assessment |
|---|---|---|
| 1. Stale sparse transpose | Open | The accessor is gone, but the implementation and new test explicitly recognize retained writable aliases. |
| 2. Failed diagonal probe | Fixed | Direct probing now stages the diagonal. The second-application failure regression checks the entire output. |
| 3. Output aliasing | Fixed | Recursive storage checks precede writes for the supplied operator types. Callback storage has a documented caller precondition. |
| 4. Late nested scalar refusal | Fixed | Recursive validation prevents the original partial write. It introduces a separate false refusal described below. |
| 5. In-domain backward stability | Open | The arithmetic is unchanged. The narrowed claim conflicts with the binding numeric domain. |
| 6. Misaligned block diagonal | Fixed | Whole-operator probing supplies the missing diagonal, including the two-row identity example. |
| 7. Host/device numerical inputs | Fixed | The generators are reseeded inside each space loop. |
| 8. Refusal coverage | Fixed | The additional beta cases, forbidden callbacks and transpose-offset overflow regression address the cited omissions. |

## Blocking findings

Header paths below are relative to `kernels/algebra/operator/include/imce/kernels/algebra/`. Test paths are relative to `kernels/algebra/operator/`.

### 1. Retained sparse values can still invalidate the transpose

`matrix_operators.h:375–377,415–430,434–443,469–474` and `tests/matrix_operators_test.cc:352–369`.

The operator moves the original CSR storage and constructs an independent transpose. Its new overlap test explicitly retains a writable view, then accesses it after ownership transfer.

Under that retained-view convention, take a one-entry CSR containing 2, retain its writable `values()` view before constructing the operator, and write 3 through that view afterwards. Ordinary application to `[1]` and diagonal extraction give 3. Transpose application gives 2. The overlap check protects operator outputs only.

There is also a contract inconsistency in the regression itself. `foundation/array/include/imce/foundation/array/array.h:105–106` limits an array view's validity to the first move from its owner. The new test retains precisely such a view across `MakeCsr`, which moves the values array.

Establish one consistent ownership contract. Either isolate the operator's numerical storage from retained writable aliases, or explicitly invalidate and prohibit their use after transfer and replace the regression that relies on an expired view. Test consistency of all three operations under every permitted modification.

### 5. The accuracy exception cannot narrow A1's domain

`linear_operator.h:53–58,70–76`, `matrix_operators.h:226–231`, `research/claims/CLM-LINOP-OPERATORS.yaml:72–76`, and `docs/OS.md:541–549`.

The original float counterexample remains valid. Use a dense row of 256 entries equal to `2^60` followed by 255 equal to `-2^60`, with every input-vector entry `2^60`, `alpha=2^-60` and `beta=0`.

The exact result is `2^60`. The host loop in `foundation/linalg/blas23/include/imce/foundation/linalg/blas2.h:117–131` accumulates `2^128` before cancellation and returns infinity.

Every supplied array entry, scalar and exact result is in-domain. The array precondition therefore holds. The exception for intermediate overflow changes the accuracy obligation, and A1 contains no such exception. The foundation routines' narrower bounds do not override the binding rule for this node.

Implement range-safe evaluation for the promised domain, including the corresponding banded, sparse and composition paths, and add independent boundary regressions. Alternatively, obtain an explicit change to the acceptance domain before claiming this narrower guarantee.

### 9. Product validation rejects a valid orientation

`composite_operators.h:264–271,279–290` and `tests/composite_operators_test.cc:317–349`.

`ProductOperator::ScaleChecked` checks both factors with both `1` and `alpha`. Execution applies the inner factor with `1` and the outer factor with `alpha`.

For float, take `P = I · Shift(I, 2)`, `alpha=2^60`, `x=[2^-60]` and `beta=0`. Ordinary application should produce `[3]`. The inner shift receives scale 1, so its derived scalar is 2. The outer identity receives `2^60`. Every scalar actually required is valid.

The new validation nevertheless rejects `2^60 × 2` for the inner shift. The new test explicitly expects this erroneous refusal in both orientations.

Pass the requested orientation through recursive scale validation and validate only the scales used by that execution. Test the successful ordinary application and the refused transpose separately, then exchange the factors to cover the opposite orientation. Retain the callback-count and unchanged-output checks for genuine refusals.

### 10. The new failed-probe guarantee does not hold through composites

`linear_operator.h:65–68`, `composite_operators.h:152–169,506–544`, and `research/claims/CLM-LINOP-OPERATORS.yaml:38–40`.

Construct `S = I + C`, where `C` is a two-dimensional callback operator without a diagonal function whose second probe fails. Start with `d=[7,8]`. The sum writes the identity diagonal into `d` before probing `C`. The failure returns with `d=[1,1]`.

An aligned block operator containing the same callback can similarly zero the caller's diagonal before probing fails.

The direct callback regression passes, but the new general statement that `Diagonal()` leaves its output unchanged when probing fails is false.

Stage composite diagonal results until all nested probes succeed, and add sum and aligned-block failure regressions checking the complete sentinel output and callback status.

### 11. The interface record and its check omit the new public methods

`research/interfaces/operator.json:14–20,44`, `linear_operator.h:439–467`, `kernels/algebra/operator/cmake/check_interface.cmake:68–70,85–87`, and `research/claims/CLM-LINOP-OPERATORS.yaml:61–64`.

The claim says the interface record lists the class's methods. It omits `CheckScale` and `SharesMemoryWith`. The generated probe iterates only over the listed names, so removal or renaming of either new method escapes that check. The diagonal description also retains the old aligned-block limitation.

Update the interface record to include both public methods and describe the probing fallback. Extend the interface check to enforce the promised method inventory and add a missing-method mutation.

## Non-blocking observations

- The moved-from sparse restriction is now explicit. The previously documented mixed-compiler limitation remains.
- `tests/composite_operators_test.cc:274–292` checks only `Diagonal()` for the two-row identity representation. Running the common `CheckOperator` helper there would make its coverage match the other misaligned representation.
- The incremental diff stays within declared outputs and node records. I found no layer or vendor-boundary violation. The numerical references remain independently evaluated.
- The previous failed review record preserves the supplied subject and its report's SHA-256 matches. The current claim remains proposed with no attached execution evidence at the reviewed commit. Round-two execution outcomes are unverified here.

Reviewed the committed changes from `ff89d4dcbffe` through `79df5e767ca6` and the generated brief. I did not build the project or run ctest.

VERDICT: return
