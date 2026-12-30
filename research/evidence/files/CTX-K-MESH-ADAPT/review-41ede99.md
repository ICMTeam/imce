SUBJECT: ce122bd9773eac288e509651a440423174f4ae1b15b88e4b567398f036c2c31c

Reviewer: codex (codex exec --sandbox read-only, reasoning effort medium; it wrote none of the node). Local paths are shortened to <repo> and <home>.

## Findings ledger

| Finding | State | Assessment |
|---|---|---|
| 1. Overlapping transfer spans | Fixed | Temporary storage and overlap regressions remain intact. |
| 2. Degenerate simplices after refinement | Fixed | Resolution screening and result validation remain intact. |
| 3. Conservation on unequal children | Fixed | Computed measure ratios and distinguishing regressions remain intact. |
| 4. Undocumented initial conformity requirement | Fixed | Both headers and claims retain the precondition. |
| 5. Overflow in the 3D conformity oracle | Fixed | The bounded orientation predicates remain intact. |
| 6. Indistinguishable sibling values | Fixed | Independent current-cell values and unequal-merge assertions remain intact. |
| 7. Circular constraint oracle | Fixed | The independent hanging-node oracle remains intact. |
| 8. Tree containment and marked splits | Fixed | Containment and expected-child checks remain intact. |
| 9. Bit-for-bit coordinates | Fixed | Independent bit-pattern comparisons remain intact. |
| 10. Vacuous 1D and 3D bisection checks | Fixed | Hand-derived subdivisions and depth checks remain intact. |
| 11. Incomplete refusal checks | Fixed | Existing comparisons remain intact. The new threshold refusal uses the same comprehensive helper. |
| 12. Degenerate green triangle after coarsening | Fixed | Resolution screening and compacted-result validation remain intact. |
| 13. Hanging vertex introduced by rounding | Fixed | The resolution condition and closed-cell predicate remain intact. |
| 14. Loosened tree constraint tolerance | Fixed | Both independent residual assertions retain `1e-15`. |
| 15. Restriction regressions cannot distinguish equal weights | Fixed | The 1D exact-ratio and 2D conservation regressions remain intact. |
| 16. Incomplete non-dyadic corner and area checks | Fixed | Corner and area assertions now cover every level from 0 through 20. |
| 17. Coordinates assigned to the wrong lattice points | Fixed | All 64 distinct anchors and their corresponding corner offsets remain checked. |
| 18. Incorrect \(M\) in the 1D resolution fixture | Fixed | The interval `[1-t,1]` retains \(M=1\) and exact computed \(\rho=t\). |
| 19. Resolution-dependent bounds identified with fixed bounds | Fixed | The bounds are distinguished, the coarsening shape factor is correctly scoped, and the false equality assertion is removed. |
| 20. Rounded reference weakens the uniform tree coordinate check | Fixed | Both endpoints are promoted before subtraction, and the coordinate comparison remains in long double. |

**No new blocking findings.**

## Assessment of the changes

### 16. Non-dyadic tree coverage

`kernels/mesh/adapt/tests/tree_mesh_test.cc:1055–1103`

The test now independently sums leaf areas before every refinement and after the twentieth refinement. Each of those 21 states also has a corner-level assertion and an exact far-corner coordinate assertion.

The square reference uses the promoted binary64 value of `0.3`, matching the supplied mesh bounds and the revised TREE claim. The relative tolerance remains \(2^{-46}\).

The previous hypothetical intermediate-level area defect would now be detected.

### 19. Mesh-dependent conservation bounds

`kernels/mesh/adapt/include/imce/kernels/mesh/adapt_transfer.h:55–115`  
`kernels/mesh/adapt/include/imce/kernels/mesh/bisection_mesh.h:81–85`  
`research/claims/CLM-MESH-ADAPT-BISECTION.yaml:47–60`

The revised documentation resolves both counterexamples from review 5.

- The fixed subdivision estimates and mesh-dependent conservation expressions are presented separately. The interval at equality no longer contradicts their stated relationship.
- The coarsening shape factor is restricted to merged children and restored parents. Taking the maximum over both complete meshes, as the tests do, gives a valid weaker bound even with an untouched sliver.
- The partition argument now accounts for restored parents and the common red region in red-green replacement.

The conservation coefficients and test tolerances are unchanged. The previous numerical assessment of those coefficients remains applicable.

`kernels/mesh/adapt/tests/bisection_mesh_test.cc:739–757`

The additional equality fixture independently establishes that the interval has length \(2^{-32}\), its midpoint is exactly representable, and both children have length \(2^{-33}\). The shorter interval exercises `kNumerical`, the diagnostic, unchanged mesh state and unchanged sentinel transfer.

### 20. Uniform tree coordinate reference

`kernels/mesh/adapt/tests/tree_mesh_test.cc:1112–1146`

The rectangle-area reference now promotes the endpoints before computing either extent. The coordinate reference evaluates

\[
\mathrm{lower}+(\mathrm{upper}-\mathrm{lower})(i+\mathrm{bit})/8
\]

in long double, with an absolute tolerance of \(2^{-52}\) also expressed in long double.

For the previous counterexample on axis 1 at \(k=5\), the corrected reference gives an error of \(1.015625\) tolerance units. The revised assertion rejects it.

The distinct-anchor, level, range and corner-offset assertions remain intact.

## Non-blocking observations

- `kernels/mesh/adapt/tests/bisection_mesh_test.cc:738` describes the shorter interval as having “rho one ulp below.” The decrement is \(2^{-52}\), whereas the binary64 spacing immediately below \(2^{-32}\) is \(2^{-85}\). The fixture and claim specify the actual endpoints correctly. The comment could simply say “shorter by \(2^{-52}\).”
- `kernels/mesh/adapt/tests/bisection_mesh_test.cc:645–646` describes the two rounded horizontal differences in the \(2^{56}\) fixture as \(-2^{56}\). Both actually round to \(-2^{56}+16\). They remain identical, so the determinant still vanishes and the revised claim holds.
- The area assertions convert the long-double residual and reference scale to double for their final comparison. The area accumulation and endpoint subtraction are performed in long double. Keeping the final comparison in long double would improve consistency.

## Scope, acceptance and evidence

I reviewed the committed range `26f9cf94ce7e..41ede9916125`, both commit messages, the generated brief, acceptance A1, the three claim revisions, the changed headers and tests, and the review-5 evidence record.

The changes preserve coverage of A1 across the tree, bisection and red-green test suites. I found no weakened test, newly circular reference, layer violation, dependency change or engine-invariant violation. The changes remain within `kernels/mesh/adapt` and the node's research records.

The archived review-5 report has SHA-256 `752db377f371f8f29e2cc1a8c58ccf0758b800e31e7e904ae3125d78f770e9dd`, matching its evidence record. Its recorded failure and run-log entry agree.

All three claims remain proposed. Passing test and integration evidence is still required before gluing. This is an independent static review of the specified subject. I did not build the project or run tests.

VERDICT: accept
