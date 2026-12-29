SUBJECT: 6fb36f33375d917461ba7897ab9d5d1c9ae87c10db799314206ff5fc07457fa1

Reviewer: codex (codex exec --sandbox read-only, reasoning effort high; it wrote none of the node). Local paths are shortened to <repo> and <home>.

## Blocking findings

### Implementation

1. **Point location rejects points within the claimed reference tolerance.** `kernels/mesh/simplex/include/imce/kernels/mesh/unstructured_mesh.h:1214–1218` widens the physical bounding box by only one tolerance times its extent. For the triangle `(0,0), (1,0), (1,1)`, take reference coordinates `(-7.5e-13, -7.5e-13)`. Both satisfy `InReference`, but their physical image `(-1.5e-12, -7.5e-13)` fails the bounding-box check. The result is `kIndex`, contrary to CLM-MESH-SIMPLEX-TOPOLOGY. Use a conservative bound for the image of the tolerance-expanded reference cell, or remove that rejection, and test this case.

2. **Newton inversion misses a strictly interior point of a valid hexahedron.** `unstructured_mesh.h:790–811,1221–1227`. Construct the eight corners by evaluating
   `F(u,v,w) = (u+f,v+f,w)`, where `f = uv − (31/4)(u−v)(2w−1)`.
   This is a trilinear, injective map with positive Jacobian determinant `1+u+v` throughout the reference cube. The interior point `(3/4,1/4,3/4)` maps to `(-1,-1.5,0.75)`. Newton's first iteration from the centre lands exactly at `(-1/4,-3/4,3/4)`, where the determinant is zero. `Locate` consequently returns `kIndex`. Add a safeguarded inversion or a reliable fallback and a regression using these corners and point.

3. **An accepted hexahedron can have negative reported measure.** `unstructured_mesh.h:601–610,1148–1160,1343–1347`. Take the corners of `F(u,v,w) = ((1−12w)u,(1−5w/4)v,w)`. The corner determinants are `1` and `11/4`, so construction succeeds. The exact integral of the determinant is `−5/8`, which `CellMeasure` returns to rounding despite its positive-measure contract. The refinement claim expressly permits corner-positive cells with interior folds, so the construction and geometry contracts need reconciliation. Reject cells for which the promised measure cannot hold, or restrict and enforce the geometry preconditions. Add this regression.

4. **Periodic candidate filtering loses an exact match.** `kernels/mesh/simplex/include/imce/kernels/mesh/periodic_matching.h:271–278`. Let `A = 2^15`, `d = 2^-37` and use the quadrilateral `(0,0), (A,0), (A+d,1), (d,1)`. With translation `(-A,0)` and zero tolerance, the right edge maps exactly onto the left edge vertex by vertex. Its averaged first coordinate rounds to `A`, giving translated key zero, while the target key is `2^-38`, outside the `2^-40` window. Compute a conservative rounding bound using the original coordinate magnitudes or use a candidate search that cannot exclude a qualifying pair. Test against the brute-force result.

5. **An unmatched candidate can invalidate an otherwise unambiguous periodic matching.** `periodic_matching.h:138–155,284–287`. Use a quadrilateral `(0,0), (1,0), (1,1), (0,1/16)` with translation `(1,0)` and tolerance `1/8`. Both vertices of its short left edge are near the same lower-right vertex. Neither is near two target vertices, and no one-to-one edge match exists. The `used` check nevertheless returns ambiguity and aborts the entire search, including any valid matches elsewhere. Return no match for this collision, distinguish genuine ambiguity from failed candidates, and test both cases.

6. **VTK allocates from a count already rejected as impossible.** `kernels/mesh/simplex/include/imce/kernels/mesh/mesh_import.h:753–760`. After valid points, end a small file with `CELLS 1 1000000000`. `ReadCount` sets `size` and returns `kEndOfFile`, but `MakeHostVector` still attempts to allocate and initialise eight billion bytes before the status check. This contradicts the IO claim's before-allocation refusal and can terminate the process. Return immediately on failed count or size validation, before constructing `raw`. Add a guarded allocation regression for the connectivity size.

7. **Malformed import data can be silently accepted.** `mesh_import.h:143–149,273–274,346–354`. A coordinate token `+-1` becomes the accepted number `-1` after the leading plus is removed. Also, a lower-dimensional boundary element referencing an unlisted node is discarded before its references are validated. For example, change the boundary line `10 20` in the MSH 2.2 square to `10 999`. The retained triangles still import successfully. Reject double signs and validate node references of skipped elements as well as retained ones. Add malformed Gmsh and VTK fixtures.

8. **Gmsh section skipping can reject valid input.** `mesh_import.h:631–639`. A physical name such as `"region $EndPhysicalNames west"` contains the terminator as a blank-delimited token. The reader stops inside the quoted name and rejects the remaining text between sections. Match the actual section-end line as documented and add a fixture with this physical name.

### Checks weaker than their claims

9. **The purported non-planar hexahedron is planar.** `kernels/mesh/simplex/tests/point_location_test.cc:176–177` and `research/claims/CLM-MESH-SIMPLEX-TOPOLOGY.yaml:46–48`. The four heights `1,2,3,2` lie exactly on `z=1+x+y`. The claimed 125-point non-planar-top inversion test never exercises a non-planar top. Use heights with a nonzero bilinear mixed term and retain the independent reference-point checks.

10. **Several topology assertions are missing or overstated.** `tests/unstructured_mesh_test.cc:128–136,210–258,395–412`. The written edge-table test omits the second triangle endpoint and both quadrilateral endpoints. The two-triangle test checks only the interior facet's complete `FacetCells` record and only three of six neighbour entries. The box fixtures have dyadic side lengths `1.5,3,4.5` despite the claim of non-dyadic sides. A wrong boundary local number or an omitted endpoint can escape the stated written-table checks. Complete the independent tables and use genuinely non-dyadic intended bounds or correct the fixture description.

11. **The oversized-input test cannot establish refusal before reads.** `tests/unstructured_mesh_test.cc:577–595`. The mapping is `PROT_READ`, so an implementation that reads the first coordinate before checking the counts still passes. Protect the oversized reservations against reads and also guard the coordinate input in the excessive-cell case, or narrow the claim to the status actually checked.

12. **Refinement checks only the aggregate boundary count.** `tests/mesh_refinement_test.cc:157–160` and `research/claims/CLM-MESH-SIMPLEX-REFINE.yaml:18–19`. An omitted child facet on one coarse boundary facet and an extra one elsewhere preserve this count. Construct each coarse facet's expected subdivision independently and compare its child vertex sets with the fine boundary, checking completeness and uniqueness.

13. **The box and projection checks omit claimed properties.** `tests/mesh_generation_test.cc:67–74,122–129,251–260,276–282`. The quadrilateral vertices' second coordinates and the interval's final vertex are unchecked. Translating every quadrilateral vertically preserves the checked areas and first coordinates. The 95% projection test trusts the generator's own counter, so reporting every boundary vertex as projected would pass even with fewer than 95% geometrically projected. Check every coordinate and independently count boundary vertices satisfying the projection residual.

14. **Strict-orientation import coverage is incomplete.** `tests/mesh_import_test.cc:141–159` and `research/claims/CLM-MESH-SIMPLEX-IO.yaml:34–37`. Only MSH 2.2 is read under `kRequirePositive`. Ignoring that argument for MSH 4.1 or VTK would pass. Exercise strict refusal for all claimed square fixtures, including CRLF VTK.

## Non-blocking observations

- `unstructured_mesh.h:1073–1079` describes the area-vector length as the facet measure. For a warped bilinear face, the integrated area vector's norm generally differs from its surface area. Clarify the documentation. Similarly, `CellCentroid` is explicitly a vertex average, which can differ from the geometric centroid.
- `research/interfaces/mesh_simplex.json` is a new node-owned research interface bound by all three claims, although the context lists only `kernels/mesh/simplex` under `outputs.paths`. Declare it explicitly for consistency with CTX-K-MESH-GRID.
- I found no weakening of existing tests, upward layer dependency, vendor API use, or engine-invariant violation. The new implementation uses the tensor grid through its public interface.
- The reviewed commit contains proposed claims and the activation record, with no completed CPU evidence yet. As requested, this was a static review. I did not build the project or run tests, and have not treated the concurrent remote rounds as completed evidence.

VERDICT: return
