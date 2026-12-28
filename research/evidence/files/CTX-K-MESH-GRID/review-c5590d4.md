SUBJECT: cf82dc538b087aaeafa81b598a4adfe98c3a88e04e8dd92851606b645d24b926

Reviewer: codex (codex exec --sandbox read-only, reasoning effort high; it wrote none of the node). Local paths are shortened to <repo> and <home>.

## Blocking findings

1. **A1 — The grid-size guard can overflow before rejecting the grid.** `kernels/mesh/grid/include/imce/kernels/mesh/tensor_grid.h:972–976`

   Three bounded axes with respectively `2^20 - 1`, `2^20 - 1` and `2^24 - 1` cells have `2^64` nodes. The first two factors pass the `2^40` limit. Multiplying by the third causes signed `int64_t` overflow before the comparison, so the promised `kShape` refusal is unreliable. This is a structural size validation defect, independent of floating-point intermediate range.

   Check `count > kMaxGridNodes / (axes[a].cells() + 1)` before multiplying. Add a regression covering this product and preservation of the input axes.

2. **A1 — Cell-average quadrature can evaluate outside the cell.** `kernels/mesh/grid/include/imce/kernels/mesh/tensor_grid.h:1330–1342`

   On the single cell `[1, 2^55]`, the rounded width is `2^55` and the rounded centre is `2^54`. At the trapezoidal node `-1`, the computed coordinate is `0`. A function returning `1` throughout the cell and `3` for `x < 1` consequently produces average `2` instead of `1`. All inputs are in domain and no overflow or underflow occurs.

   Use the stored endpoints directly for rule nodes `-1` and `1`, and constrain interior coordinates to the cell, as `IntegrateInterval` already does. Test the actual callback coordinates and resulting averages.

3. **A1 — The existing 1D implementation has not moved onto the common interface.** `kernels/mesh/grid/include/imce/kernels/mesh/tensor_grid.h:403–435,486–505,989–996` and `docs/PLAN.md:128–131`

   `TensorGrid<1>` shares the multidimensional interface, but `UniformMesh` remains an independent implementation. Existing 1D callers continue to execute the old implementation exclusively. The conversion also has a narrower supported size range. For example, `MakeUniformMesh(0, 1, 2^31 + 1)` succeeds and its conversion returns `kShape`.

   The referenced PLAN explicitly requires moving the existing code onto the generalisation. Rule 5 provides the reopening and re-verification route for that work. Establish a shared implementation preserving the existing API and numerical results, with the necessary owner re-verification, or obtain a specification change explicitly accepting the conversion-only scope.

4. **A1 — Several expected values depend on the implementation being tested.** `kernels/mesh/grid/tests/tensor_grid_test.cc:293–295,525–547,625–655,712–720,794–802`

   The node-numbering test checks a round trip, so matching erroneous permutations can pass. The graph reference reads grid-produced indices, nodes and periodicity. The polynomial-average reference obtains its cell indices and integration limits from the same grid used by the sampler. For example, incorrectly dropping periodicity on axis 0 of the 3D graph case would remove the wraparound edges from both the implementation and its reference.

   Derive reference indices, endpoints, periodic flags, parent widths and containing intervals from independent test fixtures and explicit indexing formulas. Retain the consistency checks as additional assertions.

5. **A1 — The claimed exhaustive face agreement skips boundary faces.** `kernels/mesh/grid/tests/tensor_grid_test.cc:450–471` and `research/claims/CLM-MESH-GRID-TENSOR.yaml:34–36`

   The test immediately continues after accumulating a boundary face's area. A wrong `Neighbour` result on a 3D bounded end would therefore escape this comparison. Interior comparisons also omit the neighbour's boundary flag.

   Check the neighbour, boundary flag, part and retained cell for every boundary face, and both neighbour flags and cells for every interior face.

6. **A1 — The exactness and domain checks are weaker than stated.** `kernels/mesh/grid/tests/tensor_grid_test.cc:132–134,199–207,225–245,769–789`

   `EXPECT_EQ` cannot distinguish opposite signs of zero, despite the bit-for-bit claim. The size refusal uses the implementation's own maximum, so changing that maximum can leave the test passing. The coordinate-location tests never establish acceptance of the claimed nonzero domain limits. A `Locate` implementation rejecting exactly `2^-500` would pass them.

   Compare node bit representations, use independently specified size limits, and exercise both location APIs at the accepted numeric endpoints on suitable grids.

7. **A2 — The factory and reflection tests do not establish all the claimed properties.** `kernels/mesh/grid/tests/boundary_conditions_test.cc:75–105,196–214` and `research/claims/CLM-MESH-GRID-BOUNDARY.yaml:17–22`

   The factory test omits coefficients for inflow, periodic, outflow, reflecting and the default, and omits several `has_data()` assertions. An outflow condition with `alpha = 1` would pass. Reflection uses the node's own `OutwardNormal` to construct the expected result, and `EXPECT_NE(before, after)` allows an incorrect transition to tangential flow.

   Check every factory and the default against an explicit table of kind, coefficients and data presence. Construct normals independently from the axis and side, and assert the exact incoming and outgoing classifications before and after reflection.

8. **A1 — The interface check overstates its comparison with the headers.** `kernels/mesh/grid/cmake/check_interface.cmake:65–79` and `research/claims/CLM-MESH-GRID-TENSOR.yaml:57–59`

   The dimension check requires only one occurrence of the constraint anywhere in the header. The numbering check compares JSON with a literal without examining the implementation. Changing the numbering implementation would leave this interface check passing.

   Add independent compile-time dimension checks and behavioural numbering checks tied to the declared interface, or accurately narrow the claim about what the interface script establishes.

## Non-blocking findings

- `tensor_grid.h:202–203,256–259,277–285` — An empty bounded axis reports one node despite having no storage. A moved-from periodic axis can execute modulo zero in `Cell()`. Define safe empty-axis query behaviour or document explicit nonempty preconditions.
- `tensor_grid.h:486–505` — Conversion from `UniformMesh` bypasses the scalar endpoint domain checks. Add the checks and corresponding refusal tests for consistency. The triggering endpoint values are outside the review's numeric domain.
- `tests/no_exceptions.cc:69–76` — The file comment promises every public template in every dimension, but conditional instantiation omits several boundary factories in lower dimensions. Instantiate those specialisations or narrow the comment.
- `boundary_conditions.h:15–22` — Several entries of the documentation table run together, obscuring the boundary-condition definitions.

The mixed-condition interpretation, caller-owned velocity field, specular reflection semantics and host-only evidence scope are reasonable for A2. The committed changes stay within the declared outputs and node records. No existing test was weakened. I found no engine-invariant violation or vendor dependency.

The review covered committed content at `c5590d468131`. Both claims remain proposed. I did not build the project, run tests or judge the pending remote results.

VERDICT: return
