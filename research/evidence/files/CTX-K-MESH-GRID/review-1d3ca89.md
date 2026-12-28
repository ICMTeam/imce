SUBJECT: a9b29633fe4d11859193f898952b48f2687d94ac574fa43ab86611c6e31d25a1

Reviewer: codex (codex exec --sandbox read-only, reasoning effort medium; it wrote none of the node). Local paths are shortened to <repo> and <home>.

## Findings ledger

| Previous finding | State | Assessment |
|---|---|---|
| F1 — Grid-size overflow | Fixed | The division guard and overflow regression remain intact. |
| F2 — Quadrature outside the cell | Fixed | Endpoint handling, clamping and coordinate checks remain intact. |
| F3 — Existing 1D implementation | Open | The migration requirement remains unchanged and awaits the lead's decision. |
| F4 — Independent expected values | Fixed | Independent refinement and location references remain intact. |
| F5 — Boundary-face agreement | Fixed | Independent face enumeration and neighbour assertions remain intact. |
| F6 — Exactness and domain checks | Fixed | All four signed domain-limit combinations remain covered. |
| F7 — Factories and reflection | Fixed | Independent factory, normal and flow references remain intact. |
| F8 — Interface comparison | Fixed | The claim still distinguishes literal interface checks from behavioural numbering tests. |
| NB1 — Empty-axis queries | Fixed | Existing refusal checks remain intact. `Node(0)` now safely returns NaN on empty axes. |
| NB2 — Conversion endpoint domain | Fixed | Both endpoint checks and refusal coverage remain intact. |
| NB3 — Exception-disabled instantiation | Fixed | Factory instantiations remain intact. |
| NB4 — Documentation table | Fixed | Separate boundary-condition entries remain intact. |
| N1 — Preservation of rejected axes | Fixed | All three refusal fixtures retain their complete before-and-after comparisons. |
| N2 — Exhaustive face enumeration | Fixed | Independent enumeration of all 27 faces remains intact. |
| N3 — Lost test coverage | Fixed | Restored boundary, volume and graph checks remain intact. The revised graph helper preserves their assertions. |

No new blocking findings.

## Blocking finding

### F3 — A1 still requires migration of the existing 1D mesh

`research/contexts/CTX-K-MESH-GRID.yaml:18–26`, `docs/PLAN.md:128–131`, `research/claims/CLM-MESH-GRID-TENSOR.yaml:18–20`, `kernels/mesh/grid/include/imce/kernels/mesh/tensor_grid.h:505–528,1012–1020`

The referenced specification requires the node introducing tensor grids to migrate the existing implementation. The claim explicitly acknowledges that `UniformMesh` remains unchanged. This round changes neither requirement nor implementation.

**Failing scenario.** Existing callers of `UniformMesh::Locate` still execute the independent implementation at `kernels/mesh/include/imce/kernels/mesh/uniform_mesh.h:158–182`. Furthermore, `MakeUniformMesh(0, 1, 2147483649)` succeeds while both conversion functions return `kShape`, as demonstrated by `kernels/mesh/grid/tests/tensor_grid_test.cc:199–204`.

**Fix.** Migrate the existing mesh onto a shared implementation, preserve its API and recorded numerical results, and reopen and re-verify affected owners under rule 5. Alternatively, obtain an explicit specification change permitting conversion-only integration and its narrower supported range, then align the acceptance and claim.

The pending lead decision leaves F3 open.

## Incremental change

The pointer-access changes are correct for the committed allocations and fixtures.

- `tensor_grid.h:227–238` retains the debug index assertion. The owning rank-one host array has contiguous storage, so indexing its data pointer preserves populated-axis coordinates. Foundation resets moved-from arrays to empty layouts and supplies a null pointer for zero-span views. The NaN fallback therefore covers both documented empty states.
- `tensor_grid_test.cc:763–782` preserves the graph traversal and expected values. Invalid reads now produce `ADD_FAILURE()` before returning, so an early return cannot silently satisfy an expected empty row. A legitimate empty adjacency requires no dereference.

No claim or existing test was weakened. A2 remains satisfactory.

## Non-blocking finding

**NB5 — New NaN behaviour lacks a direct regression assertion.** `kernels/mesh/grid/tests/tensor_grid_test.cc:217–232` checks the default and moved-from axes but never calls `Node(0)`. Add `EXPECT_TRUE(std::isnan(e->Node(0)))` inside the existing loop to protect the newly documented behaviour. The current claim makes no explicit assertion about that return value.

## Scope and records

I reviewed all six commits in `b480bd7..1d3ca89692af`, including their messages, evidence records and run-log entries. The generated brief matches the requested subject. The previous review report's SHA-256 matches its evidence record.

The two debug passes and two release failures are recorded consistently against the previous subject. Both release excerpts identify `imce.build.tidy` as the sole failing test. The changes remain within declared outputs and node records. I found no new layer, dependency or engine-invariant violation.

Both claims remain proposed. I did not build the project, run tests or independently verify the reported local analyzer results. Round-four evidence remains pending.

VERDICT: return
