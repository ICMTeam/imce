SUBJECT: 8b142b0339bccdd5d668b4431b8ac07f2b1bc7443b7c0d71a64d7b5f929a0ef1

Reviewer: codex (codex exec --sandbox read-only, reasoning effort medium; it wrote none of the node). Local paths are shortened to <repo> and <home>.

## Findings ledger

| Previous finding | State | Assessment |
|---|---|---|
| 1. Stored-value agreement | Fixed | Separate working and serialized decimal comparisons enforce their respective tolerances. |
| 2. Torsion independence | Open | The Laplacian detects incorrect normalization, but the boundary condition remains unchecked. |
| 3. Sod independence | Fixed | Independent star-density relations, Euler residuals and fan matching address the reported defects. |
| 4. Landau convergence | Fixed | Exhaustion raises an exception. Both dispersion evaluations check the other implementation's root. |
| 5. BGK pointwise residual | Fixed | The comparison now uses \(M-\tau\,df/dt\) independently of the exported value. |
| 6. Reference inventory | Fixed | `SPEC` independently fixes the required inventory, parameters, result keys and accuracy assignments. |
| 7. Byte and directory checks | Fixed | Byte equality and the complete directory listing address both counterexamples. |
| 8. Interface digest and types | Fixed | The digest is recomputed and recursive comparison distinguishes JSON types. |
| 9. Shared-primitive mutation | Fixed | The Machin mutation exercises a shared primitive. The Bessel mutation remains. |
| Toro citation | Fixed | The citation now names Table 4.3. |
| Primitive citations | Fixed | OEIS supplies the longer constants and the A&S figures use the cited precision. See the regression observation below. |
| Milne, Landau, pendulum and H citations | Fixed | Specific sources have been added. |
| Accuracy scope and Landau precision | Fixed | The interface distinguishes decimal accuracy from binary64 representation. The claim specifies 45 digits for the Landau cross-check. |

## Blocking findings

File references below are under `benchmarks/references/extended/`.

### 1. Torsion still lacks an independent check of the boundary-value solution

`reference_e.py:558–595`, `mutation_test.py:185–187`

Changing line 574 to `return u_value + D("0.01")` shifts every torsion reference by 0.01. The transposed evaluation receives the same shift. Central second differences cancel the constant, so the new Laplacian residual also passes. Regeneration and interface refresh preserve agreement despite violating the specified zero Dirichlet condition.

The new normalization mutation addresses only part of previous finding 2. The claimed independent cross-check still cannot distinguish solutions differing by this homogeneous contribution.

**Fix:** Independently evaluate the boundary-value solution, or supplement the PDE residual with independent boundary checks that constrain the additive constant. Add a constant-offset mutation. Avoid directly evaluating the current series at a nondecaying endpoint without adapting its termination rule.

### 2. The checksum parser silently discards an unterminated final record

`reference_e.py:1780–1793`

The new `split("\n")[:-1]` unconditionally discards the last component. Append a fourth checksum record containing 64 zeros, two spaces and `expected.json`, without a terminating newline. Refresh the interface's file and directory hashes. The checker sees only the original three records and accepts a manifest containing a conflicting checksum for `expected.json`.

The previous `splitlines()` implementation examined this record. This is a regression in the checksum check.

**Fix:** Compare the complete manifest bytes with the canonical three generated checksum lines, or validate the terminating newline before removing the final empty component. Add the conflicting unterminated-record mutation.

### 3. The Landau mutation no longer tests a wrong formula

`mutation_test.py:179–181,194–196`, `reference_e.py:311–331`

The previous wrong-branch mutation was removed. Its replacement changes the trapezoid step from `Im(z)/40` to `Im(z)/4`. That tests insufficient quadrature resolution. The second new mutation tests premature Newton termination. Both retain the correct dispersion-function formulas.

Consequently, the mutation suite no longer demonstrates the claim's stated wrong-formula mutation for every entry. The previous round's evidence explicitly exercised the incorrect sign in the complex error-function expression.

**Fix:** Retain the two new cases and restore a Landau formula mutation. If the restored defect now causes intentional nonconvergence during regeneration, require that specific failure explicitly in the harness, or choose a convergent incorrect formula that fails the named numerical check.

## Non-blocking observations

- `reference_e.py:1684–1686` reduces the standalone erf and Bessel comparisons from 15 to 10 decimal places. This corrects the attribution but loses five digits of regression sensitivity. Preserve the earlier comparisons using independently supported higher-precision constants alongside the published ten-place checks.
- `reference_e.py:344–364` checks the Prothero–Robinson differential equation without checking its initial condition. Replacing the transient by twice its amplitude preserves that equation. An explicit `y(0) == D(par["y0"])` check would provide inexpensive additional coverage. The current claim expressly permits an equation-based comparison.
- `reference_e.py:1623–1624,1707–1708` converts working values directly to binary64 while describing the exports as the nearest doubles of the stored decimals. I independently checked all 108 committed values and found no discrepancy. Converting the formatted decimals directly would make that relationship structural.

## Scope and evidence

The incremental range contains the previous evidence commit and the corrective implementation commit. Changes remain within the two permitted outputs and the node's research records. All nine A1 classes remain represented. I found no dependency, layer or engine-invariant violation.

The available `EVD-REFE-CHECK-2` record matches the requested subject and HEAD. Its raw output hash, the four file hashes, the interface hash and the independently recomputed directory digest agree. Round-two mutation and digest evidence were not available during this review. The previous round's records bind the earlier subject.

I reviewed the committed diff, code, tests and available records without modifying files, building the project, running ctest or executing the repository test scripts.

VERDICT: return
