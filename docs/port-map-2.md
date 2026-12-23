# Second port map

| | |
|---|---|
| Node | CTX-SCOPE-2 |
| Pins | [references.lock](references.lock) |
| Extends | [port-map.md](port-map.md), which stays the record for the baseline modules |
| Checked by | `tests/capabilities/check_port_map_2.py` and the CTX-SCOPE-2 result records in `research/evidence/` |

[port-map.md](port-map.md) decides the reference code of the 33 baseline
modules. This page decides every other path of asc-cpp, MdeCpp and
MdeMat at their pinned commits: together the two pages decide every file
of the three references, and no path of this page equals, contains or lies
inside another path of either page. Where [port-map.md](port-map.md)
itself names a file under two decisions (for example asc-cpp
`src/sparse/reference_blas.cc`, dropped by one row and rewritten by
another), that page's rows stand as written. This page also records the
licence and provenance findings for the data and third-party material in
the references.

## 1. Rule

Lead decision of 23 December 2026: new work copies no reference code.
References are read for behaviour, published coefficients and test
design. The decisions keep the meaning of [port-map.md](port-map.md)
section 1:

| Decision | Meaning |
|---|---|
| rewrite | The nodes named write their own code. They read the listed paths for behaviour, published coefficients and test cases; no line, comment or file structure is carried over. |
| drop | The listed reference material is not carried into IMCE in any form. |

No path here is `port`. Code already ported under
[port-map.md](port-map.md) stays, with its attribution in
[NOTICE](../NOTICE). A node named in a `rewrite` row may read the paths;
it is not required to, and a node not named may read them as well. Expected
values in tests still come from independent references (binding rule 2),
never from these paths.

## 2. Licence findings

The data, third-party material and provenance records inside the
references, as found at the pins. Reading is allowed for all of it. Carrying any of it into IMCE needs
what the last column says, and the decision rows of section 3 carry none of
it.

| Source | Path | Material | Licence found | Finding for IMCE |
|---|---|---|---|---|
| asc-cpp | `data/random` | Sobol direction numbers `new-joe-kuo-6.21201` by Frances Y. Kuo and Stephen Joe | BSD-3-Clause-style licence in `data/random/LICENSE.joe-kuo`: source must retain the notice, binaries must reproduce it, no endorsement | Direction numbers are published data. CTX-F-RANDOM takes them from the upstream file published by Joe and Kuo, not from asc-cpp, writes the Joe–Kuo notice to `notices/CTX-F-RANDOM.txt`, and the release reproduces it (H2). asc-cpp's copy and its generated table stay dropped ([port-map.md](port-map.md) section 6). |
| asc-cpp | `docs/architecture/decisions/0017-third-party-provenance.md` | asc-cpp's ADR 0017 (Proposed): clean-room use of MdeCpp, per-import provenance, Sobol and Lebedev data blocked | asc-cpp's Apache-2.0 | asc-cpp's own policy, written for MdeCpp's earlier revision `f6294e9079262682ce63ae7ff2d8a643e658bf5d`, whose root `LICENSE` was the GNU GPL version 3; it treated MdeCpp conservatively as GPL-3.0-only. For IMCE, MdeCpp's status is that of [port-map.md](port-map.md) section 3 (Apache-2.0 at the pin, the lead's record). Its block on Sobol and Lebedev data agrees with the rows here: IMCE copies neither. |
| asc-cpp | `docs/provenance` | asc-cpp's review and disposition ledger of MdeCpp at MdeCpp commit `f6294e9079262682ce63ae7ff2d8a643e658bf5d`, which record that revision's GPL-3.0 `LICENSE` | asc-cpp's Apache-2.0 | Records of asc-cpp's own restart, read for the behavioural catalogue of MdeCpp. For IMCE, MdeCpp is the later revision pinned in [references.lock](references.lock), Apache-2.0 with the lead's record ([port-map.md](port-map.md) section 3). |
| MdeCpp | `random` | Direction numbers in `random/data/sobol.txt` and `random/data/sobol.bin`, and generator classes credited to Vigna, to Blackman and Vigna, and to O'Neill | Third-party material, excluded from copying in [port-map.md](port-map.md) section 3, item 5 | The direction numbers are not the Joe–Kuo set: `sobol.txt` assigns `v[2][1] = 1`, while `new-joe-kuo-6.21201` gives dimension 3 the initial values `1 3`. MdeCpp does not state where they come from, so their provenance is unresolved; they stay excluded and unused. CTX-F-RANDOM uses only the Joe–Kuo data of the row above, and writes the generators from the published algorithms. |
| MdeMat | `third_party/lebedev` | `sphere_lebedev_rule` MATLAB code and tables, attributed to Dmitri Laikov and John Burkardt | GNU LGPL, version not named upstream; LGPL 3 texts supplied (`COPYING`, `COPYING.LESSER`, `NOTICE`) | Not copied: LGPL code cannot enter the Apache-2.0 tree under ADR 0001. CTX-K-QUAD-2 takes the rules from Lebedev and Laikov, Doklady Mathematics 59(3), 1999, 477–481, or computes them, and checks them by exact integration of spherical harmonics. The runtime copy under `toolbox/+mdemat/+common/+integrate/private` is dropped. |
| MdeMat | `third_party/distmesh` | DistMesh by Per-Olof Persson | MIT (`LICENSE`, `NOTICE`, `provenance.json`) | MIT would allow copying with the notice, but the lead's rule copies nothing new: CTX-K-MESH-SIMPLEX writes its generator from Persson and Strang, SIAM Review 46(2), 2004. |
| MdeMat | `third_party/htucker` | htucker 1.2 by Christine Tobler and Daniel Kressner | BSD-2-Clause (`LICENSE`, `src/COPYRIGHT.txt`, `provenance.json`) | Read for behaviour by CTX-K-LOWRANK; written from Kressner and Tobler, ACM TOMS 40(3), 2014 (Algorithm 941). |
| MdeMat | `third_party/tt_toolbox` | Selected TT-Toolbox files by Oseledets and co-authors | MIT (`LICENSE`, `provenance.json`) | Read for behaviour by CTX-K-LOWRANK; written from Oseledets, SIAM J. Sci. Comput. 33(5), 2011. |
| MdeMat | `third_party/ganapol` | Ganapol transport reference studies and `.mat` data | No licence file | Neither code nor data is copied. CTX-REF-E computes its references independently or cites the published benchmark tables (Ganapol, *Analytical Benchmarks for Nuclear Engineering Applications*, OECD/NEA, 2008). |
| MdeMat | `docs/references` | Published papers (PDF) | Copyright of their publishers | Cited by reference, never redistributed. |
| MdeMat | `tests/fixtures/records` | Numeric record fixtures of MdeMat's own tests (`provenance.json`) | MdeMat's MIT licence | MdeMat's own data; read for test design with `tests`. |
| MdeMat | `buildUtilities/symbolic/basis-provenance.json` | Provenance of MdeMat's generated basis tables: generator, symbolic expressions and source hashes | MdeMat's MIT licence | MdeMat's own generated data. CTX-K-BASIS regenerates IMCE's tables from the definitions of the bases and copies none. |

Sources outside these rows are covered by their own licences as
[NOTICE](../NOTICE) lists them (asc-cpp Apache-2.0, MdeCpp Apache-2.0,
MdeMat MIT).

## 3. Port map

Paths are relative to each reference's root at the commit in the heading.
A path that is a directory covers every file below it. "Nodes" are the
IMCE contexts that read a `rewrite` row; a `drop` row names `none`.

### asc-cpp at `956a0c98a54daf271ea7369aae6874c08667412a`

| Paths | Decision | Nodes | Notes |
|---|---|---|---|
| `.clang-format`, `.clang-tidy`, `.gitattributes`, `.github`, `.gitignore` | drop | none | Repository settings and CI of asc-cpp; IMCE has its own (CTX-BUILD, CTX-OS) |
| `AGENTS.md`, `CHANGELOG.md`, `CITATION.cff`, `CODE_OF_CONDUCT.md`, `CONTRIBUTING.md`, `GOVERNANCE.md`, `README.md`, `SECURITY.md` | drop | none | Project documents of asc-cpp |
| `LICENSE`, `THIRD_PARTY_NOTICES` | drop | none | Licence texts; NOTICE records asc-cpp's licence and the Joe–Kuo notice (section 2) |
| `CMakeLists.txt`, `CMakePresets.json`, `cmake/AcquireASCCMake.cmake` | drop | none | asc-cpp's own build; IMCE's build is CTX-BUILD's, and asc-cmake is carried as `cmake/asc` |
| `cmake/ASCCppComponents.cmake`, `cmake/ASCCppConfig.cmake.in`, `cmake/ASCCppOptions.cmake`, `abi` | rewrite | CTX-F-PACKAGE | Read for components, the package configuration file, options and recorded public-header and ABI manifests |
| `cmake/GenerateBlasCoverage.cmake`, `docs/blas-coverage.md` | rewrite | CTX-F-BLAS23 | Read for the BLAS coverage table and how it is generated |
| `cmake/GenerateRandomCrosswalk.cmake`, `docs/random-crosswalk.md`, `tools/random/generate_sobol_table.py` | rewrite | CTX-F-RANDOM | Read for the crosswalk of engines and distributions and for how the Sobol table is generated; the direction numbers are data (section 2) |
| `benchmarks/dense`, `benchmarks/dense_cuda` | rewrite | CTX-F-BLAS23, CTX-F-PERF | Read for benchmark design |
| `benchmarks/sparse`, `benchmarks/sparse_cuda` | rewrite | CTX-F-SPARSE, CTX-F-PERF | Read for benchmark design |
| `benchmarks/random`, `benchmarks/random_cuda`, `benchmarks/random_storage` | rewrite | CTX-F-RANDOM, CTX-F-PERF | Read for benchmark design |
| `benchmarks/hardening`, `tools/hardening`, `tests/hardening`, `tests/cmake`, `tests/consumer`, `tests/downstream`, `tests/package`, `docs/installation.md`, `docs/downstream-integration.md`, `docs/package-capabilities.md`, `docs/support-matrix.md` | rewrite | CTX-F-PACKAGE | Read for hardening presets, installation, consumer and package tests |
| `docs/performance.md` | rewrite | CTX-F-PERF | Read for the measurement protocol |
| `docs/CMakeLists.txt`, `docs/Doxyfile.in`, `docs/README.md`, `docs/api`, `docs/api-compatibility.md`, `docs/architecture`, `docs/contracts`, `docs/examples`, `docs/extension-guide.md`, `docs/getting-started.md`, `docs/migration`, `docs/modules`, `docs/provenance`, `docs/references.md`, `docs/release-process.md` | drop | none | Documentation of asc-cpp's own API, architecture and process; the behaviour it describes is read through the code entries of docs/port-map.md and this table |
| `examples` | drop | none | Examples of asc-cpp's API |
| `release`, `tools/release`, `tools/ci`, `tools/documentation` | rewrite | CTX-H4-RELEASE | Read for the release checklist, manifests and validation |
| `include/asc/core.h`, `include/asc/dense.h`, `include/asc/expression.h`, `include/asc/utilities.h`, `include/asc/core/export.h`, `include/asc/dense/export.h`, `include/asc/utilities/export.h`, `src/core/CMakeLists.txt`, `src/dense/CMakeLists.txt`, `src/expression/CMakeLists.txt`, `src/utilities/CMakeLists.txt`, `tests/CMakeLists.txt`, `tests/allocation_observation.h`, `tests/architecture`, `tests/core/CMakeLists.txt`, `tests/core/expect_contract_failure.cmake`, `tests/dense/CMakeLists.txt`, `tests/utilities/CMakeLists.txt` | drop | none | Umbrella and export headers and build files of asc-cpp; IMCE's layer targets are CTX-BUILD's |
| `include/asc/core/providers/cuda.h`, `include/asc/core/providers/cuda_export.h`, `tests/core_cuda` | rewrite | CTX-F-EXEC-2 | Read for the CUDA execution provider and its tests (ADR 0012, ADR 0016) |
| `include/asc/dense/providers/cuda.h`, `include/asc/dense/providers/cuda_export.h`, `tests/dense/blas_test.cc`, `tests/dense_cuda` | rewrite | CTX-F-BLAS23 | Read for the cuBLAS provider and BLAS tests |
| `include/asc/random.h`, `tests/random`, `tests/random_cuda`, `tests/random_dense`, `tests/random_dense_cuda`, `tests/random_sparse`, `tests/random_sparse_cuda` | rewrite | CTX-F-RANDOM | Read for behaviour and test design, including the statistical tests |
| `include/asc/sparse.h`, `tests/sparse`, `tests/sparse_cuda` | rewrite | CTX-F-SPARSE | Read for behaviour and test design |
| `tests/compile` | rewrite | CTX-F-SCALARS, CTX-F-SPARSE, CTX-F-PACKAGE | Read for header self-containment and negative compile tests |
| `tests/expression` | rewrite | CTX-F-SCALARS | Read for expression tests over the new scalar types |
| `tests/core/configuration_test.cc` | rewrite | CTX-F-CONFIG | Read for configuration tests |

### MdeCpp at `29ceef487397beb5d65022a3757cd20f03abf60e`

| Paths | Decision | Nodes | Notes |
|---|---|---|---|
| `.gitignore`, `.vscode`, `CLAUDE.md`, `CPPLINT.cfg`, `LICENSE`, `README.md`, `mdecpp.h`, `analyze/analyze.h`, `integrate/integrate.h`, `mesh/mesh.h`, `odeint/odeint.h`, `simulate/simulate.h` | drop | none | Settings, licence text, documents and umbrella headers |
| `algebra/CMakeLists.txt`, `analyze/CMakeLists.txt`, `docs/CMakeLists.txt`, `generic/CMakeLists.txt`, `integrate/CMakeLists.txt`, `mesh/CMakeLists.txt`, `miniapps/CMakeLists.txt`, `odeint/CMakeLists.txt`, `simulate/CMakeLists.txt`, `tests/CMakeLists.txt`, `tests/unit_test_main.cc`, `tests/common`, `tests/CONVERTING_TESTS.md` | drop | none | MdeCpp's build files and test harness |
| `docs/approx_migration.md`, `docs/memory.md`, `docs/migration.md`, `docs/physics_migration.md` | drop | none | Migration notes of MdeCpp's own history |
| `generic/utility/config.cc`, `generic/utility/optparser.cc`, `simulate/config.h`, `tests/generic/unit_test_optparser.cc` | rewrite | CTX-F-CONFIG | Read for configuration and option parsing; docs/port-map.md drops the headers from the baseline io module |
| `generic/utility/timer.cc` | rewrite | CTX-F-PERF | Read for timing behaviour |
| `integrate/integrator.h`, `tests/integrate/unit_test_integrate.cc` | rewrite | CTX-K-QUAD-2 | Read for the integrator interface and test design |
| `mesh/indexer.cc`, `tests/mesh/unit_test_mesh.cc` | rewrite | CTX-K-MESH-GRID | Read for multi-dimensional indexing |
| `tests/geometry/unit_test_geometry.cc` | rewrite | CTX-K-GEOMETRY | Read for test design |
| `miniapps/physics_common.h`, `tests/simulate/unit_test_simulate.cc` | rewrite | CTX-S-COMMON | Read for shared solver utilities |
| `tests/algebra/unit_test_blas.cc` | rewrite | CTX-F-BLAS23 | Read for test design |
| `tests/algebra/unit_test_decomp.cc`, `tests/algebra/unit_test_lapack.cc`, `tests/algebra/unit_test_eigen.cc` | rewrite | CTX-F-FACTOR | Read for test design; the Eigen wrapper itself stays dropped |
| `tests/analyze/unit_test_analyze.cc` | rewrite | CTX-K-ESTIMATE-2 | Read for test design |
| `tests/fem/unit_test_fem.cc` | rewrite | CTX-K-FEM | Read for test design |
| `tests/functional/unit_test_basis.cc` | rewrite | CTX-K-BASIS | Read for test design |
| `tests/functional/unit_test_linear.cc`, `tests/functional/unit_test_nonlinear.cc` | rewrite | CTX-S-GAS | Read for test design of linear and nonlinear (Maxwellian) functionals |
| `tests/generic/unit_test_carray.cc`, `tests/generic/unit_test_expr.cc`, `tests/generic/unit_test_indexing.cc`, `tests/generic/unit_test_marray.cc`, `tests/generic/unit_test_mindex.cc`, `tests/generic/unit_test_uarray.cc` | rewrite | CTX-F-SCALARS | Read for array test design |
| `tests/generic/unit_test_spmarray.cc` | rewrite | CTX-F-SPARSE | Read for test design |
| `tests/random/unit_test_generator.cc`, `tests/random/unit_test_perm.cc`, `tests/random/unit_test_sampler.cc` | rewrite | CTX-F-RANDOM | Read for test design; MdeCpp's `random` itself is third-party material (docs/port-map.md section 3) |
| `tests/visualize/unit_test_visualize.cc` | rewrite | CTX-F-DATAIO | Read for VTK output tests |

### MdeMat at `e223978f52bd30519488f24e7e8f0d52409e9d18`

| Paths | Decision | Nodes | Notes |
|---|---|---|---|
| `.gitattributes`, `.github`, `.gitignore`, `CONTRIBUTING.md`, `LICENSE`, `MdeMat.prj`, `README.md`, `resources`, `buildfile.m`, `runTests.m`, `setupMdeMat.m` | drop | none | Repository settings, MATLAB project metadata and entry scripts |
| `benchmarks` | rewrite | CTX-F-PERF, CTX-K-LOWRANK, CTX-K-SLDG, CTX-S-RADIATION | Read for benchmark and study design |
| `buildUtilities` | rewrite | CTX-K-BASIS, CTX-K-FEM-FAMILIES | Read for the symbolic generation of basis tables and the element-family verification; the build and GUI scripts are not used |
| `docs/references` | drop | none | Published papers; cited by reference, never redistributed (section 2) |
| `docs/mathematics`, `docs/design`, `docs/fem-elements.csv`, `docs/low-rank.md`, `docs/mesh-and-rendering.md` | rewrite | CTX-K-FDM, CTX-K-FEM, CTX-K-FEM-FAMILIES, CTX-K-DG, CTX-K-SLDG, CTX-K-LOWRANK, CTX-K-GEOMETRY, CTX-K-OPTIMIZE, CTX-S-HYPERBOLIC, CTX-S-PARABOLIC, CTX-S-RADIATION, CTX-S-PLASMA | Read for the mathematics, element tables and method designs |
| `docs/README.md`, `docs/architecture.md`, `docs/examples.csv`, `docs/examples.md`, `docs/experiments.md`, `docs/native-acceleration.md`, `docs/performance-audit.md`, `docs/performance.md`, `docs/plan.md`, `docs/standards.md` | drop | none | MdeMat's own architecture, plan, GUI and MEX documentation |
| `tests` | rewrite | CTX-REF-E, CTX-K-FDM, CTX-K-FEM, CTX-K-DG, CTX-K-SLDG, CTX-K-LOWRANK, CTX-S-RADIATION, CTX-S-PLASMA, CTX-S-HYPERBOLIC | Read for test design; expected values in IMCE come from independent references (binding rule 2) |
| `third_party/distmesh` | rewrite | CTX-K-MESH-SIMPLEX | Read for behaviour; written from Persson and Strang (2004) (section 2) |
| `third_party/ganapol` | rewrite | CTX-REF-E | Read for benchmark design; no file is copied (section 2) |
| `third_party/htucker`, `third_party/tt_toolbox` | rewrite | CTX-K-LOWRANK | Read for behaviour of hierarchical Tucker and tensor-train formats (section 2) |
| `third_party/lebedev` | rewrite | CTX-K-QUAD-2 | Read for behaviour only; the rules come from the publication (section 2) |
| `toolbox/+mdemat/+application/+electromagnetic` | rewrite | CTX-S-ELLIPTIC-SYS | Curl-curl problems |
| `toolbox/+mdemat/+application/+elliptic` | rewrite | CTX-S-ELLIPTIC-2 |  |
| `toolbox/+mdemat/+application/+experiment`, `toolbox/+mdemat/experiments.m` | rewrite | CTX-APP-STUDY | Experiment definitions and studies |
| `toolbox/+mdemat/+application/+hyperbolic` | rewrite | CTX-S-HYPERBOLIC |  |
| `toolbox/+mdemat/+application/+parabolic` | rewrite | CTX-S-PARABOLIC |  |
| `toolbox/+mdemat/+application/+plasma` | rewrite | CTX-S-PLASMA |  |
| `toolbox/+mdemat/+application/+radiation`, `toolbox/+mdemat/+custom/+kinetic` | rewrite | CTX-S-RADIATION, CTX-K-PHASE-SPACE-2 |  |
| `toolbox/+mdemat/+application/FiniteDifferenceSolver.m`, `toolbox/+mdemat/+common/+fdm` | rewrite | CTX-K-FDM |  |
| `toolbox/+mdemat/+application/discretizeBox.m`, `toolbox/+mdemat/+data/+index` | rewrite | CTX-K-MESH-GRID |  |
| `toolbox/+mdemat/+application/femConvergence.m`, `toolbox/+mdemat/+common/+fem` | rewrite | CTX-K-FEM, CTX-K-FEM-FAMILIES |  |
| `toolbox/+mdemat/+application/+internal`, `toolbox/+mdemat/+internal`, `toolbox/+mdemat/+common/+execution`, `toolbox/+mdemat/+custom/+execution`, `toolbox/+mdemat/+utils/+array`, `toolbox/+mdemat/+utils/+base`, `toolbox/+mdemat/+utils/+environment`, `toolbox/+mdemat/+utils/+visual` | drop | none | MATLAB process, worker, environment and graphics support |
| `toolbox/+mdemat/+common/+dae` | drop | none | Differential-algebraic equations are out of scope (lead decision of 2026-12-23) |
| `toolbox/+mdemat/+common/+geometry`, `toolbox/+mdemat/+data/+geometry` | rewrite | CTX-K-GEOMETRY |  |
| `toolbox/+mdemat/+common/+integrate/private` | drop | none | MdeMat's runtime copy of the LGPL Lebedev code (section 2) |
| `toolbox/+mdemat/+common/+integrate/ClosedNewtonCotesRule.m`, `toolbox/+mdemat/+common/+integrate/GaussHermiteRule.m`, `toolbox/+mdemat/+common/+integrate/GaussLegendreRule.m`, `toolbox/+mdemat/+common/+integrate/GaussLobattoRule.m`, `toolbox/+mdemat/+common/+integrate/GaussTrapezoidalRule.m`, `toolbox/+mdemat/+common/+integrate/IntegrationRule.m`, `toolbox/+mdemat/+common/+integrate/Integrator.m`, `toolbox/+mdemat/+common/+integrate/LebedevRule.m`, `toolbox/+mdemat/+common/+integrate/MonteCarloOrthotopeRule.m`, `toolbox/+mdemat/+common/+integrate/MonteCarloSphereRule.m`, `toolbox/+mdemat/+common/+integrate/MultiLevelIntegrator.m`, `toolbox/+mdemat/+common/+integrate/OrthotopeRule.m`, `toolbox/+mdemat/+common/+integrate/PeriodicTrapezoidalRule.m`, `toolbox/+mdemat/+common/+integrate/RichardsonIntegrator.m`, `toolbox/+mdemat/+common/+integrate/SphereRule.m`, `toolbox/+mdemat/+common/+integrate/describeRepresentation.m`, `toolbox/+mdemat/+common/+integrate/restoreRepresentation.m`, `toolbox/+mdemat/+common/+integrate/sampleToMoments.m`, `toolbox/+mdemat/+common/+integrate/weightedGram.m` | rewrite | CTX-K-QUAD-2 | Quadrature rules, Monte Carlo and Richardson integration |
| `toolbox/+mdemat/+common/+interpolate`, `toolbox/+mdemat/+data/+sample` | rewrite | CTX-K-INTERP |  |
| `toolbox/+mdemat/+common/+linalg` | rewrite | CTX-F-FACTOR, CTX-K-KRYLOV, CTX-K-DIRECT |  |
| `toolbox/+mdemat/+common/+lowrank`, `toolbox/+mdemat/+data/+lowrank` | rewrite | CTX-K-LOWRANK |  |
| `toolbox/+mdemat/+common/+ode` | rewrite | CTX-K-TIME-RK, CTX-K-TIME-MULTISTEP |  |
| `toolbox/+mdemat/+common/+optimize` | rewrite | CTX-K-OPTIMIZE |  |
| `toolbox/+mdemat/+common/+splitting` | rewrite | CTX-K-TIME-EXP |  |
| `toolbox/+mdemat/+common/+spm` | rewrite | CTX-F-SPARSE |  |
| `toolbox/+mdemat/+common/+symbolic`, `toolbox/+mdemat/+data/+function`, `toolbox/resources/basis` | rewrite | CTX-K-BASIS | Function bases and their tables; IMCE regenerates its tables |
| `toolbox/+mdemat/+custom/+dg` | rewrite | CTX-K-DG |  |
| `toolbox/+mdemat/+custom/+sldg` | rewrite | CTX-K-SLDG |  |
| `toolbox/+mdemat/+data/+mesh` | rewrite | CTX-K-MESH-SIMPLEX |  |
| `toolbox/+mdemat/+utils/+analyze` | rewrite | CTX-K-ESTIMATE-2 | Convergence and error analysis |
| `toolbox/+mdemat/+utils/+io` | rewrite | CTX-F-DATAIO |  |
| `toolbox/doc`, `toolbox/resources/experiments.json`, `toolbox/resources/study-migrations.json`, `toolbox/resources/toolbox.json` | drop | none | MATLAB help pages and toolbox metadata |
| `toolbox/examples` | rewrite | CTX-H3-DOCS, CTX-H5-DOCS | Read for example design |

## 4. Check

`tests/capabilities/check_port_map_2.py <imce-root> <refs-root>` reads
the references at the pins of [references.lock](references.lock) (cloned
by `tools/fetch-refs.sh`) and fails unless

- the three headings of section 3 name asc-cpp, MdeCpp and MdeMat at their
  pinned commits;
- every path is canonical and exists at its pin, every decision is
  `rewrite` or `drop`, a `rewrite` row names existing contexts and a
  `drop` row names `none`;
- no path of a source equals, contains or lies inside another path of this
  page or a path [port-map.md](port-map.md) decides (sections 4 and 6);
- every file at each pin lies inside a path decided here or there;
- every licence, notice, copying, copyright or third-party file below a
  reference's root, and every file (at the root as well) whose name
  contains "provenance" or that lies in a directory named `provenance`,
  lies inside a path of section 2, and every path of section 2 exists at
  its pin.

The check reads paths and decisions; whether a decision is the best one,
and whether the findings of section 2 are right, is reviewed, not checked.
It does not resolve files that [port-map.md](port-map.md) itself places
under two of its rows.
