SUBJECT: f0422f2075870559c097eee5a8a4512d984fb31c85dba8c92559fe4ef90b7607

Reviewer: codex (codex exec --sandbox read-only, reasoning effort medium; it wrote none of the node). Local paths are shortened to <repo> and <home>.

## Findings ledger

| Previous finding | State | Assessment |
|---|---|---|
| 1. Overlapping transfer spans | Fixed | Temporary storage protects both transfer functions. The new tests exercise destructive overlap. |
| 2. Degenerate simplices after refinement | Fixed | Both refinement paths validate the working mesh before committing. The short-edge and degenerate-child regressions check preservation of both outputs. A related coarsening defect remains below. |
| 3. Conservation on unequal children | Open | The original interval counterexample is fixed. The largest-axis fraction still produces incorrect geometric transfer in higher dimensions. |
| 4. Undocumented initial conformity requirement | Fixed | Both headers and claims explicitly require a conforming initial complex. |
| 5. Overflow in the 3D conformity oracle | Fixed | Projected orientations remove the quartic products. The enforced coordinate bound suffices for the remaining integer arithmetic. |
| 6. Indistinguishable sibling values | Fixed | Both suites independently populate current cells and require unequal values to merge. |
| 7. Circular constraint oracle | Fixed | The independent hanging-node oracle, inconsistent values, random conforming fields and distinct refusal sentinels address the original defects. The tolerance change is discussed below. |
| 8. Tree containment and marked splits | Fixed | The tests check containment and every expected child key. |
| 9. Bit-for-bit coordinates | Fixed | The tests compare the independently calculated coordinates as 64-bit patterns. |
| 10. Vacuous 1D and 3D bisection checks | Fixed | Hand-derived connectivity, coordinates, tags and levels establish actual subdivisions. Random rounds check marked-cell depth. |
| 11. Incomplete refusal checks | Fixed | The default 3D mesh, public limits, root counts and first and last invalid sources in both matrices are covered. |

## Blocking findings

### 3. The largest-axis fraction does not establish geometric transfer

`kernels/mesh/adapt/include/imce/kernels/mesh/adapt_transfer.h:171–190`, `bisection_mesh.h:56–78,373–384,475–481,652–660`, `red_green_mesh.h:59–70,372–384`.

Let \(d=2^{-52}\). Give the bisection mesh these vertices in index order:

- \(A=(1,0)\)
- \(C=(1+3d,0)\)
- \(B=(1+3d,2d)\)

The initial triangle is positive and conforming. Its refinement edge is \(AB\). The rounded midpoint is \(Z=(1+2d,d)\), and the largest-axis fraction is \(2/3\). Both children are nondegenerate, and the working mesh passes validation.

The parent area is \(3d^2\). The two child areas are \(1.5d^2\) and \(d^2\). For child values `{1,0}`, coarsening produces \(2/3\), changing the integral from \(1.5d^2\) to \(2d^2\).

The vertex transfer also gives \(2/3\) for the old linear field \(u=y/(2d)\), whose value at the stored vertex is \(1/2\). The projected edge point differs from the stored vertex by \(d/3\) in its second coordinate, vastly exceeding an ulp of that coordinate. The same midpoint and interpolation discrepancy occur under red refinement.

The revised header qualifies conservation when the midpoint lies on the edge. That qualification leaves successful subdivisions that lose part of the domain and contradicts the stated size of the off-edge rounding error. All coordinates and intermediate quantities here are in range.

**Fix:** Reject subdivisions whose realized geometry cannot support the promised geometric refinement and transfer, or validate the realized partition and compute transfer from it. Add multidimensional regressions that exercise off-edge rounding, including field reproduction and conservation.

### 12. Red-green coarsening can commit a degenerate green triangle

`kernels/mesh/adapt/include/imce/kernels/mesh/red_green_mesh.h:433–461,618–646,744–769`.

Write \(P(i,j)=(1+id,1+jd)\), with \(d=2^{-52}\). Use the four vertices

- \(A=P(0,0)\)
- \(B=P(2,3)\)
- \(C=P(5,10)\)
- \(D=P(8,0)\)

and the two positively oriented triangles `(A,B,C)` and `(B,A,D)`. They form a conforming initial complex.

Refine both roots red. In integer offsets, the rounded midpoints of \(AB, AC, BC, AD, BD\) are respectively `(1,2)`, `(2,5)`, `(4,6)`, `(4,0)` and `(5,2)`. Every red child has positive determinant. The refinement therefore passes the new validation.

Now mark only the first four output cells for coarsening. The first root is restored with one hanging edge \(AB\), so `Rebuild` creates a green pair. Its first triangle is `(C,A,Z)`, where \(Z=P(1,2)\). Since \(C-A=5(Z-A)\), that triangle has exactly zero area.

`Coarsen` commits this result and returns success. The subsequent `Mesh()` fails. The new validation in `Refine` cannot protect a green configuration first created by coarsening.

**Fix:** Validate the compacted working mesh before publishing the transfer or committing the coarsening. Refuse an invalid result with `kNumerical` and preserve both outputs, or retain the offending families. Add the above regression.

### 13. Rounded midpoints can introduce a hanging vertex into an initially conforming mesh

`kernels/mesh/adapt/include/imce/kernels/mesh/bisection_mesh.h:373–384,415–457,688–690`, `red_green_mesh.h:315–337,369–384,734–736`.

Using the same \(P(i,j)\) notation, take two disjoint triangles with vertices

- \(A=P(0,2)\), \(B=P(8,3)\), \(C=P(0,10)\)
- \(F=P(2,2)\), \(G=P(1,0)\), \(H=P(3,0)\)

For bisection, assign the first three indices in the order \(A,C,B\), making \(AB\) the refinement edge. Use positive input connectivity `(A,B,C)` and `(F,G,H)`.

The initial triangles are disjoint. Refine only the first triangle. The rounded midpoint of \(AB\) is \(Z=P(4,2)\). Its largest-axis fraction is \(1/2\), and the resulting children have positive measure. But \(F\) now lies strictly inside the new edge \(AZ\), exactly at its midpoint.

Neither midpoint map records \(F\) as the midpoint of \(AZ\). The closure therefore misses it. `MakeUnstructuredMesh` accepts the result because the two components share no vertex indices. The same construction works for red refinement.

This counterexample satisfies the newly documented initial conformity requirement. The stored output has a geometric hanging vertex, violating the conformity property used by the claims and their independent oracle.

**Fix:** Prevent off-edge rounding from creating such intersections, or detect and refuse the resulting nonconforming geometry before commit. Add regressions using initially disjoint components.

### 14. The tree constraint tolerance was loosened

`kernels/mesh/adapt/tests/tree_mesh_test.cc:914–919`, `research/claims/CLM-MESH-ADAPT-TREE.yaml:31–34`.

The previous constraint residual assertion used `1e-15`. The replacement uses `1e-14`, and the corresponding claim was relaxed. A transferred hanging value differing from its independently computed mean by `5e-15` can now pass.

Replacing the circular oracle is necessary and improves independence. The tenfold tolerance increase separately weakens the numerical check, contrary to the repository's no-weakening rule. The committed change supplies no numerical justification for losing that sensitivity.

**Fix:** Retain the independent oracle and restore the `1e-15` constraint residual assertion and claim.

## Non-blocking observations

- `tree_mesh_test.cc:847–853` counts changed vertices using the implementation's current `VertexHanging` result. Checking membership in the new oracle and absence from the old oracle would directly establish that the counted vertex *started* to hang.
- `red_green_mesh_test.cc:357–391` checks the unequal-fraction midpoint and the existence of the adjacent green pair. A subsequent refinement with independent values on that pair would give stronger coverage of the revised green-coordinate conversion.
- The previous observations concerning moved-from adaptive meshes, the complete 13-cell green flag vector and explicit interface ownership remain applicable. The tree coordinate representability limitation is now documented.

## Scope and evidence

I reviewed the committed range `53ab86bff2d2..681e0596bf9a`, both commit messages, the generated brief, acceptance A1, all three revised claims, the changed implementation and tests, and the previous review record. The previous report's SHA-256 agrees with its evidence record.

The changes stay within the node's output and research records. I found no new upward layer dependency, vendor API use or engine-invariant violation.

All three claims remain proposed with empty evidence lists at this subject. I treated the reported development runs and pending configurations as unverified. I did not build the project or run tests.

VERDICT: return
