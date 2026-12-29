SUBJECT: 22c69ec0bb6df248012f52065239a14517a2f9e17a9dab4f486f213342895774

Reviewer: codex (codex exec --sandbox read-only, reasoning effort high; it wrote none of the node). Local paths are shortened to <repo> and <home>.

## Blocking findings

### Implementation

1. **Overlapping transfer spans silently produce incorrect values.** `kernels/mesh/adapt/include/imce/kernels/mesh/adapt_transfer.h:151–158,177–186,199–211`. Refine one quadtree root and use the first four entries of a nine-entry output buffer as the old vertex values `{0,2,4,6}`. Row 1 writes `1` over old vertex 1, so row 2 subsequently copies `1` instead of `2`. Both public functions accept overlapping spans without a disjointness precondition. Compute into temporary storage or reject overlap before writing, and test both vertex and cell transfers.

2. **Successful refinement can create degenerate simplices.** `bisection_mesh.h:335–357,637–646` and `red_green_mesh.h:322–350,681–697`. An interval with endpoints `1` and `1 + 2^-52` is valid. Its rounded midpoint equals `1`. Bisection succeeds, but `Mesh()` then rejects a zero-length child. The triangle `(1,0), (1 + 2^-52,0), (1,1)` gives the analogous red-green failure. These are finite, in-domain inputs with no intermediate overflow or underflow. Detect unrepresentable or degenerate subdivisions before committing the working mesh, return an appropriate status, and test preservation of both outputs.

3. **Bisection transfer can lose conservation on a valid, nondegenerate subdivision.** `bisection_mesh.h:349–351,609–618`. Let `d = 2^-52` and bisect `[1,1+3d]`. The rounded midpoint is `1+2d`, so the children have lengths `2d` and `d`. Coarsening cell values `{0,1}` produces `0.5`, changing the integral from `d` to `1.5d`. Likewise, midpoint interpolation of endpoint values `{0,1}` gives `0.5` at a point where the old linear interpolant is `2/3`. Enforce a representability condition for the promised equal-measure subdivision or compute interpolation and restriction using the realized geometry. Add regressions with unequal child measures.

4. **Conforming closure assumes an undocumented property of the initial mesh.** `bisection_mesh.h:289–308,383–394` and `red_green_mesh.h:252–268,294–316`. `MakeUnstructuredMesh` permits a triangle with edge `(0,0)–(2,0)` adjoining two triangles whose edges partition that edge at `(1,0)`. Both adaptive constructors start with empty midpoint maps. Refining an unrelated edge leaves the existing hanging vertex undetected, and splitting the long edge can create a second vertex at its midpoint. Require and document a conforming initial simplicial complex as an input precondition, or detect and reject such input. Test the chosen contract.

### Checks weaker than their claims

5. **The claimed exact 3D conformity oracle has undefined behavior on its own fixture.** `kernels/mesh/adapt/tests/adapt_test_support.h:143–158,189–220` and `tests/bisection_mesh_test.cc:218–220`. The coplanarity determinant is cubic, but the subsequent dot product of two cross products is quartic. A root face spanning lengths `2` and `1.5` has a scaled normal component of magnitude `3 × 2^64`. Testing its own third corner evaluates a product of `9 × 2^128`, outside signed 128-bit range. The scan includes the triangle's own vertices. This invalidates the test's exact-integer evidence on the committed cases. After checking coplanarity, project onto a coordinate plane with nonzero normal component and use signed 2D orientation predicates, or use sufficiently wide arithmetic.

6. **Neither cell-transfer test distinguishes averaging from copying a single child.** `tests/tree_mesh_test.cc:835–887` and `tests/bisection_mesh_test.cc:399–425`. Both initialize random values only on the roots and carry forward the transferred values through refinement. Every sibling family consequently has equal values when coarsened. An implementation that always copies child zero passes the mean and conservation assertions. Assign independent values to the current cells before each coarsening, assert that unequal siblings actually merge, and retain the independent mean and integral checks.

7. **The tree constraint-transfer check uses the implementation under test as its oracle.** `tests/tree_mesh_test.cc:779–795`. Applying `m.ApplyConstraints` to `nu` and comparing the result with `nu` cannot detect an implementation that leaves all hanging values untouched. Moreover, the values originate on the roots, so newly hanging vertices can already have the required interpolated values. Compute expected constraints independently from `HangingOracle`, exercise deliberately inconsistent hanging values, and coarsen a field for which a newly hanging vertex must change. The wrong-size refusal at lines 984–989 also needs nonconstant sentinels, since averaging constant `2.0` values leaves them unchanged.

8. **Tree coverage and marked-split assertions do not establish the stated properties.** `tests/tree_mesh_test.cc:174–205,565–578`. Equal total volume and pairwise nonoverlap do not prove containment. Moving an interior leaf outside the box can preserve both checks and the boundary-area sum while leaving a hole. Checking that a marked key disappeared also accepts replacement by a coarser ancestor. Assert every lattice box lies inside the prescribed domain and verify that the expected children of every marked leaf exist after refinement.

9. **The bit-for-bit coordinate claim is checked with floating-point equality.** `tests/tree_mesh_test.cc:231–234,419–421` and `research/claims/CLM-MESH-ADAPT-TREE.yaml:15–16`. Returning negative zero in place of positive zero passes `EXPECT_EQ` despite different representations. Compare independently calculated coordinates through `std::bit_cast<std::uint64_t>` or narrow the claim.

10. **The 1D and 3D bisection tests can pass without performing any bisection.** `tests/bisection_mesh_test.cc:172–207,236–262,403–425`. A dimension-specific implementation that leaves the mesh unchanged and returns identity transfers satisfies the conformity, measure, round-trip and interpolation checks. Only the 2D hand case establishes an actual split and the tagged child rule. Add explicit 1D and 3D marked cases with independently written child connectivity, midpoint coordinates, tags and levels, and verify that marked cells are subdivided in the random rounds.

11. **Several claimed refusal checks are missing or incomplete.**
   - `tests/bisection_mesh_test.cc:435–451` never passes a default `UnstructuredMesh<3>` to `MakeBisectionMesh<3>`, despite `CLM-MESH-ADAPT-BISECTION.yaml:25` explicitly claiming that case. Add the `kUnsupported` assertion.
   - `tests/bisection_mesh_test.cc:64–79` and `tests/red_green_mesh_test.cc:63–78` omit the public limits from refusal-state comparisons. The bisection helper also omits `root_count()`. A refused call that changes those fields passes. Compare all of them after every refusal.
   - `tests/tree_mesh_test.cc:1016–1024` corrupts only the first vertex source. A transfer that writes preceding rows before rejecting a later invalid source passes, and invalid cell sources are never exercised. Corrupt a late source in both matrices and verify the entire sentinel output after each refusal.

## Non-blocking observations

- `tree_mesh.h:241–248` can return coincident physical coordinates for distinct lattice vertices when the box is narrower than the available floating-point resolution. The lattice topology and documented coordinate formula remain distinct from the question of physical representability. Document that limitation.
- The adaptive meshes use implicit moves while retaining scalar or fixed-array root information. Following a move, an adaptation on the source can traverse emptied vectors using stale root counts. Define a safe moved-from state or document the permitted operations.
- `tests/red_green_mesh_test.cc:192–196` checks four flags in the 13-cell coarsening case. An explicit complete flag vector would make this hand case easier to audit.
- `research/interfaces/mesh_adapt.json` is a new node-owned research interface bound by all three claims. Listing it explicitly in `outputs.paths` would make ownership clearer.

## Scope and evidence

I reviewed the committed range `5d4d487..53ab86bff2d2`, the generated brief, acceptance A1, all three proposed claims, the implementation, tests, interface and lifecycle records.

The tree neighbour search and repeated coarsening passes, bisection patch-removal logic, and red-green restoration loop are consistent with their stated combinatorial rules. I found no weakening of pre-existing tests, upward layer dependency, vendor API use or engine-invariant violation.

The claims have empty evidence lists at this commit. I treated the recorded rounds as pending, as requested. I did not build the project or run tests.

VERDICT: return
