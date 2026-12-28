SUBJECT: 1abfce33a4c61f4a731b4f8e0c476539c8f603559483a6d8af460891e0948104

Reviewer: codex (codex exec --sandbox read-only, reasoning effort medium; it wrote none of the node). Local paths are shortened to <repo> and <home>.

## Findings ledger

| Previous finding | State | Assessment |
|---|---|---|
| F1 — Grid-size overflow | Fixed | Division precedes multiplication. The regression exercises the `2^64` product. See N1 for incomplete preservation checks. |
| F2 — Quadrature outside the cell | Fixed | Stored endpoints and clamped interior points address the counterexample. Callback coordinates and averages are checked. |
| F3 — Existing 1D implementation | Open | `UniformMesh` remains independent. The referenced PLAN still requires migration. |
| F4 — Independent expected values | Open | Numbering, graph, polynomial averages and dyadic refinement improved. Non-dyadic parent widths and 3D location intervals still depend on the implementation. |
| F5 — Boundary-face agreement | Fixed | Boundary faces now exercise `Neighbour`, and both interior neighbour flags are checked. See N2 for the remaining enumeration issue. |
| F6 — Exactness and domain checks | Open | Bit comparisons, independent size constants and axis endpoint tests are present. Grid-level endpoint tests are missing. |
| F7 — Factories and reflection | Fixed | The complete factory table, independent normals and explicit flow classifications address the finding. |
| F8 — Interface comparison | Fixed | The revised claim accurately distinguishes the script's literal checks from behavioural numbering tests. |
| NB1 — Empty-axis queries | Fixed | Empty axes report zero nodes and refuse `Cell` and in-domain `Locate` queries safely. |
| NB2 — Conversion endpoint domain | Fixed | Conversion checks both ends and has refusal coverage. |
| NB3 — Exception-disabled instantiation | Fixed | Every boundary factory is instantiated in dimensions 1 through 3. |
| NB4 — Documentation table | Open | The malformed table remains unchanged. |
| N1 — Preservation of rejected axes | New, blocking | The regression checks only selected axes. |
| N2 — Exhaustive face enumeration | New, blocking | The strengthened reference still obtains its enumeration and extents from the grid. |
| N3 — Lost test coverage | New, non-blocking | The revised tests replace several earlier cases without retaining their original assertions. |

## Blocking findings

### F3 — A1 still requires migration of the existing mesh

`docs/PLAN.md:128–131`, `kernels/mesh/grid/include/imce/kernels/mesh/tensor_grid.h:414–446,499–522,1006–1014`, `research/claims/CLM-MESH-GRID-TENSOR.yaml:18–20`

The referenced specification explicitly names tensor grids as its example and assigns migration of the existing implementation to this node. The revised claim acknowledges that `UniformMesh` remains unchanged.

**Failing scenario.** Existing callers of `UniformMesh::Locate` continue to execute the separate implementation in `kernels/mesh/include/imce/kernels/mesh/uniform_mesh.h:158–182`. Furthermore, `MakeUniformMesh(0, 1, 2147483649)` succeeds while conversion returns `kShape`, now demonstrated by `tensor_grid_test.cc:197–203`.

**Fix.** Establish the shared implementation while preserving the existing API and recorded numerical results, reopening and re-verifying affected owners under rule 5. Alternatively, obtain an explicit specification change permitting conversion-only integration and its narrower supported range. The reported cost of re-verification does not change the committed acceptance requirement.

### F4 — Two expected-value dependencies remain

`kernels/mesh/grid/tests/tensor_grid_test.cc:655–665,942–978`, `research/claims/CLM-MESH-GRID-TENSOR.yaml:45–46,57–58`

- **Non-dyadic refinement.** The expected fine width still comes from `coarse.axis(0).Width(i / 3)`. A defect scaling the reported widths of both coarse and fine non-dyadic cells by the same factor can preserve the tested ratio. Derive the parent widths independently from the specified interval and coarse node formula. Retain the coarse-to-fine consistency comparison.
- **3D location.** The lattice check still obtains the containing intervals, periodic flags and upper-end convention from `g.axis(a)`. For example, moving the first interior x-node from `0.5` to `0.6` in this fixture could cause the locator and its reference to agree on the wrong containing cell at `x = 0.5`. The three explicit successful queries do not distinguish these two grids. Use independent node lists `{0, 0.5, 2}`, `{-1, -0.5, 0, 0.5, 1}`, `{4, 8}` and periodic flags `{false, true, false}` to compute the expected indices for every lattice point.

These are both outstanding parts of the previous finding. The revised graph and polynomial references are independent.

### F6 — Grid-level acceptance of numeric endpoints remains untested

`kernels/mesh/grid/tests/tensor_grid_test.cc:295–301,942–978`, `kernels/mesh/grid/include/imce/kernels/mesh/tensor_grid.h:854–869`, `research/claims/CLM-MESH-GRID-TENSOR.yaml:59–61`

The added endpoint assertions call `GridAxis::Locate` exclusively. `TensorGrid::Locate` has a separate coordinate-validation loop before dispatching to the axes.

**Failing scenario.** Changing that grid-level loop to reject a coordinate of magnitude exactly `2^-500` would leave every committed grid-location assertion passing. The same applies to `2^500`.

**Fix.** Construct suitable grids and assert successful `TensorGrid::Locate` results at all four signed nonzero limits, with independently specified cell indices. Keep the existing axis tests.

### N1 — The unchanged-input assertion misses entire axes

`kernels/mesh/grid/tests/tensor_grid_test.cc:397–424`, `research/claims/CLM-MESH-GRID-TENSOR.yaml:66–67`

The revised claim explicitly states that rejected grids leave their axes unchanged, including the new overflow regression. The `huge` case checks only axes 0 and 2. The ordinary oversized case checks only axis 2.

**Failing scenario.** A size-refusal path that moves from `axes[1]` before returning `kShape` passes both oversized-grid tests, despite destroying an input axis.

**Fix.** Assert preservation of every input axis in each refusal case. Check the original cell counts, boundary modes and representative stored coordinates against the fixture, including the middle axis of `huge`.

The current implementation performs validation before moving the axes. This finding concerns the strength of the claimed regression.

### N2 — The exhaustive 3D face reference depends on the grid's enumeration

`kernels/mesh/grid/tests/tensor_grid_test.cc:532–579`, `research/claims/CLM-MESH-GRID-TENSOR.yaml:37–42`

The new expected flags and adjacent cells use `g.cell_extents()`. The set of faces examined comes from `g.face_count(a)`, `g.face_extents(a)` and `TensorGrid<3>::Index`. The fixture independently specifies enough information to avoid all these dependencies.

**Failing scenario.** If `face_count(1)` returned five instead of six for this 3D fixture, the test would omit the last periodic face from its agreement checks. The periodic boundary-area totals would remain zero. The separate closure loop calls `Face` directly and would not detect the incorrect count or the missing neighbour comparison.

**Fix.** Use independent cell extents `(2,3,1)` and face extents `(3,3,1)`, `(2,3,1)`, `(2,3,2)`. Assert the corresponding counts `9`, `6`, `12`, enumerate the fixture indices directly, and derive the expected neighbours and flags from those indices. Retain the agreement and closure assertions.

## Non-blocking findings

- **NB4.** `kernels/mesh/grid/include/imce/kernels/mesh/boundary_conditions.h:15–22` still runs several table entries together. Put each condition on a separate Markdown table row.
- **N3.** `kernels/mesh/grid/tests/boundary_conditions_test.cc:75–112` replaces the previous 3D default-condition assertion with a 2D table entry. `tensor_grid_test.cc:612–652,737–746` also drops the direct comparison with coarse `CellVolume` and replaces the uniform 3D graph fixture with explicit-node construction. The new references are stronger in important respects, but these original cases can be retained alongside them. I found no evidence that the removals were made to accommodate a failing implementation.

## Scope and records

I reviewed the committed range `c5590d468131..0f97895eb479`, including both commit messages, the revised claims, the previous review record and its report. The generated brief matches the requested subject. The previous report's SHA-256 matches its evidence record.

Changes remain within the declared outputs and node records. I found no new layer, dependency or engine-invariant violation. The A2 implementation and revised factory and reflection assertions are satisfactory.

Both claims remain proposed. I did not build the project, run tests or assess the pending remote results.

VERDICT: return
