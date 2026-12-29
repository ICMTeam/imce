SUBJECT: 92395e07241374ea91b27983c73f547d48279f7859b4d9f7c2d1e20d7a8afa56

Reviewer: codex (codex exec --sandbox read-only, reasoning effort medium; it wrote none of the node). Local paths are shortened to <repo> and <home>.

## Findings ledger

| # | Previous finding | State | Assessment |
|---|---|---|---|
| 1 | Location bounding-box tolerance | Fixed | Conservative widening and the original triangle regression are present. |
| 2 | Newton inversion failure | Fixed | Subcell restarts address the counterexample. The regression includes the specified point and 300 additional points. The convergence limitation is documented. |
| 3 | Negative hexahedron measure | Fixed | Construction checks the eight Gauss determinants used by the measure calculation. The supplied folded cell is rejected. |
| 4 | Periodic candidate filtering | Fixed | The window accounts for original coordinate magnitudes. The exact-match regression compares against brute force. |
| 5 | Unmatched periodic candidate | Fixed | Permutation enumeration establishes whether a correspondence exists before ambiguity is reported. The collision regression is present. |
| 6 | VTK allocation after impossible count | **Open** | The original early-return defect is corrected, but the before-allocation guarantee remains incompletely enforced and tested. |
| 7 | Malformed import data | Fixed | Double signs are rejected and skipped elements’ node references are validated. |
| 8 | Gmsh section terminators | Fixed | Whole-line matching handles the quoted-name and surrounding-whitespace fixtures. |
| 9 | Non-planar hexahedron fixture | Fixed | The additional heights `1,2,4,2` give a nonzero bilinear mixed term. |
| 10 | Incomplete topology assertions | Fixed | Both edge endpoints, all facet records and all neighbour entries are checked. The claim describes the actual box bounds. |
| 11 | Oversized-input read protection | Fixed | Both inputs use `PROT_NONE` reservations in both oversized cases. |
| 12 | Refinement boundary subdivision | Fixed | Independently constructed facet children are compared against the complete fine boundary with uniqueness checks. |
| 13 | Missing box and projection checks | Fixed | Every requested coordinate and the geometric projection fraction are checked. A separate regression in the counter assertion is recorded below. |
| 14 | Strict-orientation coverage | Fixed | All four square fixtures exercise strict refusal. |
| 15 | Projection-counter assertion weakened | **New, blocking** | The previous lower bound on the reported projection count was removed. |

## Blocking findings

### 6. Impossible connectivity counts and allocation ordering

`kernels/mesh/simplex/include/imce/kernels/mesh/mesh_import.h:113–116,187–199,787–800`

`kernels/mesh/simplex/tests/mesh_import_test.cc:385–392`

`research/claims/CLM-MESH-SIMPLEX-IO.yaml:49–51`

The new early return correctly handles the original billion-entry example. However, `MaxLeft()` still rounds the remaining byte count upward when the cursor is immediately after a count token. The next token requires a separator.

After valid VTK points, end the input with `CELLS 1 4 3 0 1 `, including the final space. Seven bytes remain after the size token. Four tokens cannot fit because the first remaining byte must separate them from the size token. `MaxLeft()` nevertheless returns four, so `VtkCells()` allocates `raw` before eventually returning `kEndOfFile`.

The new regression checks only the returned status. Even the previous implementation could satisfy that assertion if its allocation succeeded or failed normally. The test cannot establish the claimed allocation ordering.

**Fix:** Account for the required leading separator in the remaining-token bound. Add an allocation guard or observable allocation hook covering impossible connectivity counts, including the billion-entry fixture and the short-input case. Verify that no connectivity allocation is attempted.

### 15. The projection-counter regression was weakened

`kernels/mesh/simplex/tests/mesh_generation_test.cc:282–307`

`research/claims/CLM-MESH-SIMPLEX-IO.yaml:27–30`

The independent geometric count is a useful addition. The change removes the previous assertion that the generator reports at least 95% of its boundary vertices as projected. The replacement checks only that its reported count does not exceed the geometric count.

For example, a regression that leaves the disk geometry unchanged but reports zero projected vertices for two-dimensional meshes passes the revised disk checks. The previous assertion would fail. This violates binding rule 3 of `docs/OS.md`.

**Fix:** Retain the new independent geometric lower bound and upper-bound comparison, and restore the original 95% lower bound on `r->projected_vertices` relative to `r->boundary_vertices`.

## Non-blocking observations

- `kernels/mesh/simplex/tests/mesh_refinement_test.cc:187–195,265` uses `EXPECT_NEAR` with zero tolerance for simplicial boundary coordinates. The refinement claim describes bitwise comparison. The separate vertex and child checks already compare bits on these fixtures. Using `Bits` in the boundary comparison would make the assertion directly match its description.
- `periodic_matching.h:124–174,352–359` intentionally rejects a correspondence when a translated vertex has multiple nearby targets, even if only one complete bijection exists. The public documentation states this conservative policy. The refinement claim could describe it equally explicitly.
- The facet-area-vector documentation now distinguishes warped faces from planar faces. The previously noted interface declaration remains unchanged.
- The incremental diff stays within the node implementation and its research records. I found no new layer, vendor API or engine-invariant violation. The recorded first-review report matches its evidence digest.

I reviewed `421cf2ec5846..851795aa72ca`, its commit messages, the generated brief, the proposed claims and the committed evidence. I did not build the project or run tests. Concurrent test rounds are outside this review’s evidence.

VERDICT: return
