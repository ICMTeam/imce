SUBJECT: 1b0c8fb8a3eac9399a80e642b24445df90868ed48422eca7a304df576a5a568c

Reviewer: codex (codex exec --sandbox read-only, reasoning effort medium; it wrote none of the node). Local paths are shortened to <repo> and <home>.

## Findings ledger

| Previous finding | State | Assessment |
|---|---|---|
| 1. Overlapping transfer spans | Fixed | Temporary storage and the destructive-overlap regressions remain intact. |
| 2. Degenerate simplices after refinement | Fixed | Both refinement paths validate before publication. The replacement determinant fixtures exercise this independently of midpoint representability. |
| 3. Conservation on unequal children | Fixed | Exact midpoint enforcement eliminates unequal geometric subdivisions. The revised transfer weights agree with the resulting geometry. |
| 4. Undocumented initial conformity requirement | Fixed | Both headers and claims retain the conforming-input precondition. |
| 5. Overflow in the 3D conformity oracle | Fixed | The bounded projected-orientation predicates remain unchanged. |
| 6. Indistinguishable sibling values | Fixed | Independent current-cell values and unequal-merge checks remain intact. |
| 7. Circular constraint oracle | Fixed | The independent oracle remains in use, including for the strengthened residual checks. |
| 8. Tree containment and marked splits | Fixed | The independent containment and expected-child checks remain intact. |
| 9. Bit-for-bit coordinates | Fixed | The independent coordinate calculations and bit-pattern comparisons remain intact. |
| 10. Vacuous 1D and 3D bisection checks | Fixed | Hand-derived subdivisions and marked-cell depth checks remain intact. |
| 11. Incomplete refusal checks | Fixed | Existing refusal coverage remains intact, with additional numerical refusals. |
| 12. Degenerate green triangle after coarsening | Fixed | Red-green coarsening validates the compacted result before publishing either output. A separate exact-midpoint fixture exercises this failure. |
| 13. Hanging vertex introduced by rounding | Fixed | Both refinement implementations refuse the disjoint-component counterexample through the exact-midpoint rule. |
| 14. Loosened tree constraint tolerance | Fixed | Both assertions and the claim restore `1e-15`. The oracle independently identifies vertices that newly start to hang. |

## New blocking findings

None.

## Review assessment

The shared `ExactMidpoint` implementation in `kernels/mesh/adapt/include/imce/kernels/mesh/adapt_transfer.h:171–194` computes the addition residual using TwoSum and checks exact halving. Both simplex refinement implementations apply it before creating a midpoint. Under the repository's numerical assumptions, this addresses the geometric cause of findings 3 and 13.

The revised half-weight bisection transfer and red-green barycentric conversion agree with exact midpoint subdivision. The hand fixtures independently specify midpoint coordinates, field values and expected transfer results. The replacement of the unequal-fraction success cases follows the revised resolution rule. The new tests retain meaningful successful subdivisions near the representability limit and separately exercise numerical refusal.

`red_green_mesh.h:735–741` validates the compacted coarsening result before modifying the caller's transfer or mesh. The new regression exercises both refusal during refinement and refusal during coarsening after successful red refinement of both roots.

`tree_mesh_test.cc:776–790,822–826,841–864,925–929` preserves the independent constraint construction, restores the original numerical sensitivity and distinguishes newly hanging vertices using the old and new oracles.

## Non-blocking observations

- `bisection_mesh.h:87–89` overstates the historical justification for successful coarsening. Closure can create and subdivide an intermediate leaf within one `Refine` call. Such a leaf need never have appeared in a previously published mesh. The exact-midpoint rule provides a stronger argument for determinant preservation through the child-zero chain, which retains the base vertex and halves one determinant column. Documenting that argument or validating the compacted result would make the guarantee clearer. I found no in-domain failing case arising from this distinction.
- `bisection_mesh_test.cc:536–607` defines a dimension-generic resolution fixture with a 1D branch but instantiates only dimensions 2 and 3. Instantiating the 1D case and explicitly refusing the former `[1, 1 + 3d]` fixture would preserve direct coverage of that historical example under the new rule.
- The previous observations concerning moved-from adaptive meshes, the complete 13-cell green flag vector and explicit interface ownership remain applicable.

## Scope and evidence

I reviewed the committed range `681e0596bf9a..96b276b5a53f`, both commit messages, the generated brief, acceptance A1, the three revised claims, implementation and test changes, and the previous review record. The previous report's SHA-256 matches its evidence record.

The changes stay within `kernels/mesh/adapt` and the node's research records. I found no new layer violation, vendor dependency or engine-invariant violation.

All three claims remain proposed. The brief reports outstanding test and integration evidence. This verdict covers the independent code review only. I did not build the project or run tests.

VERDICT: accept
