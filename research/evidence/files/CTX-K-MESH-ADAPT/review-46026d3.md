SUBJECT: ee515ce3bdb21dd11e836da340942c477bce6ae2c278409a865253ead4732c06

Reviewer: codex (codex exec --sandbox read-only, reasoning effort high; it wrote none of the node). Local paths are shortened to <repo> and <home>.

## Findings ledger

| Previous finding | State | Assessment |
|---|---|---|
| 1. Overlapping transfer spans | Fixed | Temporary storage and destructive-overlap tests remain intact. |
| 2. Degenerate simplices after refinement | Fixed | Resolution screening and validation precede publication in both implementations. |
| 3. Conservation on unequal children | Fixed | Computed child-to-parent measure ratios address the implementation defect. Direct regression coverage is insufficient, as discussed in finding 15. |
| 4. Undocumented initial conformity requirement | Fixed | Both headers and claims retain the precondition. |
| 5. Overflow in the 3D conformity oracle | Fixed | The bounded projected-orientation predicates remain intact. |
| 6. Indistinguishable sibling values | Fixed | Independent current-cell values and unequal-merge assertions remain intact. |
| 7. Circular constraint oracle | Fixed | The independent hanging-node oracle remains in use. |
| 8. Tree containment and marked splits | Fixed | The existing containment and expected-child checks remain intact. |
| 9. Bit-for-bit coordinates | Fixed | Existing independent bit-pattern comparisons remain intact. |
| 10. Vacuous 1D and 3D bisection checks | Fixed | Hand-derived subdivisions and marked-cell depth checks remain intact. |
| 11. Incomplete refusal checks | Fixed | Existing refusal-state comparisons remain intact. |
| 12. Degenerate green triangle after coarsening | Fixed | The original fixture is screened earlier. Coarsening still validates the compacted result before publication. |
| 13. Hanging vertex introduced by rounding | Fixed | The original counterexample fails the resolution condition. The new predicate catches vertices in closed cells. |
| 14. Loosened tree constraint tolerance | Fixed | Both independent residual assertions retain `1e-15`. |

## New blocking findings

### 15. The bisection tests cannot distinguish measure-weighted restriction from equal weights

`kernels/mesh/adapt/tests/bisection_mesh_test.cc:440–479,593–607,767–835`  
`research/claims/CLM-MESH-ADAPT-BISECTION.yaml:13–15`

The revised claim promises restriction using the computed measures of the children divided by the computed measure of their parent.

The existing direct restriction checks use equal-measure children. The new non-dyadic test checks only aggregate conservation with a relative tolerance of `2^-9`. Replacing both new weights with `0.5` would satisfy these checks even on unequal subdivisions within the stated geometric error bound.

A distinguishing in-domain fixture is available. Let \(d=2^{-52}\), \(N=2^{20}+1\), and bisect

\[
[1,\ 1+Nd].
\]

The interval meets the resolution condition. Round-to-nearest-even puts the midpoint at \(1+2^{19}d\). The children's lengths are \(524288d\) and \(524289d\).

Coarsening values `{0,1}` must therefore produce

\[
\frac{524289}{1048577}.
\]

Equal weights produce `0.5`, an error of approximately \(4.77\times10^{-7}\), comfortably inside the aggregate conservation tolerance.

**Fix.** Add this successful unequal-measure regression, independently specify the rounded midpoint and expected result, and check the restriction result to ordinary division-rounding accuracy. Retain the aggregate conservation checks.

### 16. The non-dyadic tree test omits the claimed level-20 corner check

`kernels/mesh/adapt/tests/tree_mesh_test.cc:1063–1083`  
`research/claims/CLM-MESH-ADAPT-TREE.yaml:45–47`

The loop checks the corner leaf and its far corner before each refinement, for levels 0 through 19. After the twentieth refinement it checks only total area.

An implementation that returns success without performing the final refinement on this non-dyadic box would pass. An incorrect level-20 corner coordinate can also escape the area check.

The separate `DeepestLevel` test establishes the result on the unit square only.

**Fix.** Check the corner leaf's existence, level and exact far-corner coordinates after the final refinement as well. If the area statement is intended to hold at every level, check the area inside the loop too.

### 17. The uniform non-dyadic tree check accepts coordinates assigned to the wrong lattice points

`kernels/mesh/adapt/tests/tree_mesh_test.cc:1097–1107`  
`research/claims/CLM-MESH-ADAPT-TREE.yaml:48–49`

The test minimizes the distance to any of the nine possible coordinates independently on each axis. It never establishes which `k` belongs to the vertex being checked.

For example, reversing both physical coordinate axes on this rectangular fixture would preserve the coordinate sets, leaf count and summed area. The check would pass despite assigning each corner the wrong physical location.

**Fix.** Derive each expected `k` from the vertex's lattice coordinate, verify the expected lattice spacing and range, and compare against that specific coordinate. The existing independent tree geometry helpers provide most of the required machinery.

### 18. The 1D resolution fixture has a different \(M\) from the claim

`kernels/mesh/adapt/tests/bisection_mesh_test.cc:682–694,707–725`  
`research/claims/CLM-MESH-ADAPT-BISECTION.yaml:47–51`

The claim and test commentary specify \(M=1\) for the boundary fixtures. The 1D fixture is `[1, 1 + t]`, whose largest coordinate magnitude is exactly \(1+t\).

Its actual threshold is \(2^{-32}(1+t)\). The chosen margins still put the two cases on the intended sides of that threshold, but the stated value of \(M\) is false.

**Fix.** Use `[1 - t, 1]` and update the claim accordingly, or retain the fixture and state its actual \(M\) and threshold.

## Numerical assessment

The principal numerical bounds in `kernels/mesh/adapt/include/imce/kernels/mesh/adapt_transfer.h:26–99,262–357` hold under the repository's stated intermediate-range assumptions.

| Quantity | Assessment |
|---|---|
| Eight roundings per 3D determinant term | Correct. Three coordinate differences, two multiplications, one minor subtraction and at most two outer additions or subtractions. |
| \(49uL^D\) | Correct. \(1.02\cdot8\cdot6=48.96\). |
| \(58uL\) and \(2^{-45}M\) | Sufficient. The squared-length evaluation and normalization fit the allowance, and \(58\cdot2\sqrt3<201<256\). |
| Bisection and green \(2^{-18}\) | Supported by the midpoint displacement and half-altitude bounds. |
| Red \(2^{-16}\) | Sufficient for the three displaced corners, including the second-order terms. |
| Computed measures \(2^{-10.5}\) | The worst stated estimate is approximately \(0.000647\), below \(0.000691\). |
| Restriction conservation \(2^{-9}\) | Sufficient. Including the child-measure and parent-measure errors and the subdivision allowance gives approximately \(0.001386\), below \(0.001953125\), with ample room for arithmetic rounding. |

The recursive-position interpretation of vertex transfer agrees with the bisection rows and red-green barycentric conversion. The coordinate error accumulates by at most \(uM\) per successive midpoint generation.

The new reproduction tolerance in `adapt_test_support.h:443–453` matches the claims. Both callers supply the completed transfer count. The bisection integral thresholds and red-green total-measure threshold also match their stated expressions.

### Closed-cell predicate

`NearlyInside()` correctly catches a vertex in the closed simplex, subject to the stated numerical domain.

For each replacement determinant, the sum of absolute permutation products is bounded by the product of the row 1-norms. The eight-rounding bound gives a coefficient below \(2^{-49}\). The rounding of the computed row norms and their product is much smaller than the available factor-of-32 margin to \(2^{-44}\).

All exact replacement determinants have a common weak sign for an interior or boundary point. The inclusive bounding-box comparisons preserve those points, and the two sign alternatives accommodate either cell orientation.

The new-cell comparison and vertex-renumbering logic also cover the specified pairs on refinement and coarsening.

## Non-blocking observations

### Vertex containment does not establish geometric nonintersection in 3D

`adapt_transfer.h:410–460`, `bisection_mesh.h:45–64,733–740`

There is an in-domain example where rounding introduces an intersection between initially disjoint tetrahedra without placing a vertex inside another cell.

Let \(d=2^{-52}\). Take the first tetrahedron in vertex-index order

\[
A=(0,1,0),\quad C=(0,2,-1),\quad
D=(0,2,1),\quad B=(1,1+d,0).
\]

Take the second tetrahedron with vertices

\[
E=(1/4,1,-2),\quad F=(1/4,1+d,14),\quad
G=(1/8,0,0),\quad H=(3/8,0,0).
\]

The plane \(y=1+dx+dz/16\) separates the initial tetrahedra, with the second strictly below it.

Bisect the first tetrahedron alone. Its refinement edge \(AB\) receives the rounded midpoint \(Z=(1/2,1,0)\). The edge \(EF\) now passes through

\[
P=(1/4,1+d/8,0),
\]

strictly inside child \(ACDZ\), with barycentric weights

\[
(1/2-d/8,\ d/16,\ d/16,\ 1/2).
\]

Both endpoints of \(EF\) are outside the children's bounding boxes in the third coordinate. The other second-tetrahedron vertices are below the boxes, and \(Z\) is outside the second tetrahedron's box in the first coordinate.

I classify this separately because the header explicitly defines its conformity condition through hanging midpoints, and the revised claim specifies a vertex-in-cell check. Neither explicitly promises detection of general edge–face intersections. The physical mesh can nevertheless acquire overlapping elements. Document this limitation or add an intersection check if downstream consumers require a geometric simplicial complex.

### Conservative refusal is possible on shape-regular cells, including coarsening

`adapt_transfer.h:97–99`, `bisection_mesh.h:755–764`, `red_green_mesh.h:784–793`

The qualification “only near slivers” is too strong.

For example, with \(d=2^{-52}\), take the disjoint triangles

- `(0,1), (0,0), (1,1+d)`
- `(1/8,1+d), (3/8,1+d), (1/4,5/4)`

Refining the first triangle moves the midpoint of its upper edge to `(1/2,1)`. Coarsening its family restores the original triangle. The vertex `(1/8,1+d)` then lies within its bounding box and outside its upper edge by a determinant of magnitude \(7d/8\), inside the predicate's slack.

Consequently, a numerical coarsening refusal is reachable even on well-shaped, initially disjoint triangles. The public refusal contract permits it. This would provide a useful regression for preservation of both outputs on coarsening refusal.

The previous non-blocking observations about moved-from meshes, the complete 13-cell green flag vector and explicit interface ownership remain applicable.

## Scope and evidence

I reviewed `96b276b5a53f..46026d39c4e0`, both commit messages, the generated brief, acceptance A1, the three revised claims, implementation and test changes, and the previous review records. The review-3 report's SHA-256 agrees with its evidence record.

The changes stay within `kernels/mesh/adapt` and the node's research records. I found no new layer, dependency or engine-invariant violation. The earlier numerical refusal fixtures remain represented under the revised resolution rule.

All three claims remain proposed. The brief reports outstanding test and integration evidence. I did not build the project or run tests.

VERDICT: return
