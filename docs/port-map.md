# Port map and provenance

| | |
|---|---|
| Node | CTX-PORTMAP |
| Pins | [references.lock](references.lock), read on 12 December 2026 |
| Replaces | ADR 0004 (MdeCpp licence), folded into section 3 |
| Checked by | the CTX-PORTMAP result records in `research/evidence/` |

This page says, for every baseline module of
[modules.csv](architecture/modules.csv), which code of asc-cpp and MdeCpp
IMCE ports, rewrites or drops, and whether each reference repository may
be copied from at all. A node that copies code follows section 5.

## 1. Decisions

| Decision | Meaning |
|---|---|
| port | The node copies the listed files from a source that [NOTICE](../NOTICE) clears for copying, adapts them to IMCE's names and standards, and keeps the attribution of section 5. |
| rewrite | The node writes its own code. The listed files are read for behaviour, published coefficients and test cases; no line, comment or file structure is carried over. A module whose references list nothing is written from `docs/mathematics/`, the contracts and the cited papers. |
| drop | The listed reference code is not carried into IMCE in any form. |

A module's decision is `port` when at least one of its entries is `port`,
and `rewrite` otherwise. Every baseline module is built, so no module is
dropped as a whole; `drop` applies to reference code.

## 2. Sources

| Source | Commit | Licence at the commit | SHA-256 of `LICENSE` | Copying |
|---|---|---|---|---|
| asc-cpp | `956a0c98a54daf271ea7369aae6874c08667412a` | Apache-2.0 | `c71d239df91726fc519c6eb72d318ec65820627232b2f796219e87dcf35d0ab4` | cleared |
| asc-cmake | `8a7dcbad3a97267cce59810aff24de800a3497a7` | Apache-2.0 | `c71d239df91726fc519c6eb72d318ec65820627232b2f796219e87dcf35d0ab4` | cleared |
| asc-os | `8f01fd8e13b5fba055ddebe1e1f740e402550cae` | Apache-2.0 | `c71d239df91726fc519c6eb72d318ec65820627232b2f796219e87dcf35d0ab4` | cleared |
| MdeCpp | `29ceef487397beb5d65022a3757cd20f03abf60e` | Apache-2.0 | `1eb85fc97224598dad1852b5d6483bbcf0aa8608790dcc657a5a2a761ae9c8c6` | cleared, except section 3, item 5 |
| MdeMat | `e223978f52bd30519488f24e7e8f0d52409e9d18` | MIT | `38fefaaf72141cf5339f7e0fe19a9e9f8009c0e6773cd942b1b2e3750505c351` | cleared, except the paths listed below |

The hashes are SHA-256 digests of the bytes of the `LICENSE` blob at each
commit, as printed by `git show COMMIT:LICENSE`. The three `asc-*` files are
the same Apache License 2.0 text; MdeCpp's is that text with CRLF line
endings.

Third-party material inside the sources keeps its own terms:

- asc-cpp `data/random/new-joe-kuo-6.21201`: Sobol direction numbers by
  Frances Y. Kuo and Stephen Joe, under the BSD-style licence in
  `data/random/LICENSE.joe-kuo`, and `src/random/sobol_table_generated.cc`,
  generated from them. A copy must reproduce that notice.
- MdeCpp: the paths of section 3, item 5, all excluded from copying.
- MdeMat: `third_party/` (`distmesh`, `htucker`, `lebedev`, `tt_toolbox`,
  `ganapol`), with its own licences, `lebedev` among them under the LGPL
  and `ganapol` without a licence file; the runtime copy of the Lebedev
  tables and helpers in `toolbox/+mdemat/+common/+integrate/private/`,
  which `third_party/lebedev/README.md` places under the same LGPL; and
  `docs/references/`, published papers and books under their publishers'
  terms. All
  three are excluded from copying; a node that needs one adds its own
  notice entry after reviewing its terms.

## 3. MdeCpp licence status

**Status: Apache-2.0. MdeCpp is a source IMCE may copy from, except the
third-party material of item 5.**

### Evidence at `29ceef487397beb5d65022a3757cd20f03abf60e`

1. `LICENSE` is the Apache License, Version 2.0, January 2004,
   SHA-256 `1eb85fc97224598dad1852b5d6483bbcf0aa8608790dcc657a5a2a761ae9c8c6`:
   the `asc-*` licence text with CRLF line endings.
2. 182 files carry the line `Copyright (C) 2025, MdeCpp team.` and 13
   carry `Copyright (C) 2025, Xiamen University, School of Mathematical
   Sciences.`; both lines continue `All rights reserved. See files LICENSE
   for details.` No file carries an SPDX identifier.
3. `README.md` names the team as Yi CAI and Liang PAN.
4. The project lead, owner of the MdeCpp repository on GitHub
   (`escapetiger`), stated on 12 December 2026: "MdeCpp所有权利都是我自己的。"
   ("All rights in MdeCpp are my own."). The statement is recorded as
   `EVD-PORTMAP-LEAD-1`, a decision by the lead, with its context in
   `research/evidence/files/CTX-PORTMAP/lead-decision-2026-12-12.md`. It
   covers the files of item 2, the 13 Xiamen University files included:
   their rights are the lead's, licensed under item 1. It also backs the
   sentence of [ADR 0001](decisions/0001-founding-decisions.md) decision 1
   that "all MdeCpp authors have agreed to Apache-2.0".
5. Parts of MdeCpp come from third parties under their own terms, which
   the statement of item 4 does not cover. They are excluded from copying:
   - `CMakeLists.txt` and the whole `config` directory. `CMakeLists.txt`
     and `config/cmake/modules/MdeCppCmakeUtilities.cmake` say they were
     modified from MFEM; `config/test.mk` carries a Lawrence Livermore
     National Security copyright and a BSD-3 notice;
     `config/cmake/modules/FindMKL.cmake` is under CMake's BSD 3-Clause
     licence; `config/config.h` cites a Stack Overflow answer for a macro.
   - The whole `random` directory. `random/generator.h` contains a
     SplitMix64 generator credited to Sebastiano Vigna and two Xoroshiro
     generators credited to David Blackman and Sebastiano Vigna, all
     released into the public domain, and a PCG32 implementation credited
     to Melissa O'Neill under Apache-2.0; `random/sobol.h` follows John
     Burkardt's published Sobol code; `random/data/sobol.txt` holds only
     direction-number assignments and `random/data/sobol.bin` exactly those
     values, and neither states their origin.
   - `integrate/lebedev_tables.h`, which says it was generated from MdeMat's
     Lebedev `ld*.m` files (LGPL, section 2), and `integrate/lebedev_rule.h`,
     which builds its rules from those tables.
   - The whole `generic/device` directory, which follows MFEM's device
     layer: `memory.h`, `memory.cc` and `memory_impl.h` keep MFEM's memory
     manager, its alias-protection methods and `Memory::New` among them,
     and `forall.h` keeps MFEM's pragma and loop-wrapper macros.
   - `algebra/eigen.h`, whose binary matrix input and output cite a Stack
     Overflow and a Computational Science Stack Exchange answer.

   The origins of `random/sobol.h` and of `generic/device` were found by
   comparison with the published code in reviews `EVD-PORTMAP-REVIEW-6`
   and `EVD-PORTMAP-REVIEW-7`; the other origins are stated in the files. A node that copies any other
   MdeCpp file first checks it for third-party origin and adds what it
   finds here.

### Decision

MdeCpp is cleared (NOTICE). Every MdeCpp entry of section 4 is still
`rewrite` or `drop`, now on engineering grounds rather than licence
grounds: MdeCpp's steppers, quadrature, meshes and solvers are built on its
own array type (`generic/array`, dropped for asc-cpp's dense arrays), its
`MDECPP_VERIFY` error model (not used, ADR 0002) and its LAPACK and Eigen
interfaces (`algebra/lapack.h`, `algebra/eigen.h`; neither library is in
`docs/dependencies.json`). Carrying that code over would mean replacing
each of those layers in every file, which is a rewrite. Coefficient
tables of steppers and quadrature rules are checked by independent
computation (binding rule 2) whichever way they are written. A node that
finds an MdeCpp file worth porting changes its row to `port` first
(section 5, rule 1).

When this record was made the CTX-PORTMAP check found no verbatim MdeCpp
line in IMCE. It reads the committed tree (it refuses a working tree that
differs from the commit) and compares, after collapsing white space, every
line of 40 or more characters of MdeCpp's code and build files (C and C++
sources and headers, CUDA, CMake, make, Python, `.in` and `.ini` files and
`Makefile`) with every line of every file of the commit outside
`research/`. Lines are left out by their first characters alone: in C,
C++, CUDA and `.h.in` files those starting with `//`, `/*`, `*/` or `* `
and a lone `*`; in the other files those starting with `#`, which also
drops `#` lines that are not comments, such as an `#include` written by a
CMake `file(WRITE ...)`. It also finds no `MDECPP_` or
`mdecpp::` identifier in those files outside Markdown documents, which name
MdeCpp symbols in prose. The scan can miss a shorter, adapted or filtered copy.

## 4. Port map

Columns 3 and 4 give the entries of each reference at the commit in the
column heading; paths are relative to that repository's root. `none`
means the reference has no code for the module.

| Module | Decision | asc-cpp at `956a0c98a54daf271ea7369aae6874c08667412a` | MdeCpp at `29ceef487397beb5d65022a3757cd20f03abf60e` | Notes |
|---|---|---|---|---|
| `foundation.core` | port | port: `include/asc/core/status.h`, `include/asc/core/result.h`, `include/asc/core/types.h`, `include/asc/core/contracts.h`, `src/core/status.cc`, `src/core/contracts.cc`, `tests/core/status_result_test.cc`, `tests/core/contract_failure_test.cc`, `tests/core/result_fatal_no_allocation_test.cc`, `tests/core/types_extents_test.cc`, `tests/core/test_support.h` | drop: `generic/core` | `Status` and `Result` as decided in ADR 0002; MdeCpp's `MDECPP_VERIFY` error model is not used |
| `foundation.runtime` | port | port: `include/asc/core/memory.h`, `include/asc/core/execution.h`, `src/core/memory.cc`, `src/core/execution.cc`, `src/core/execution_internal.h`, `tests/core/memory_execution_test.cc`; rewrite: `src/core/cuda` | rewrite: `generic/device` | `ParallelFor`, `ParallelReduce` and the device path follow ADR 0012 and `foundation/prototypes/adr0012`; asc-cpp's CUDA runtime is experimental in 1.0.0 and is read only |
| `foundation.array` | port | port: `include/asc/core/extents.h`, `include/asc/dense/array.h`, `include/asc/dense/view.h`, `include/asc/dense/layout.h`, `include/asc/dense/evaluate.h`, `include/asc/expression`, `tests/dense/array_evaluate_test.cc`, `tests/dense/layout_view_test.cc`, `tests/dense/allocation_probe.h`, `tests/dense/allocation_probe.cc`, `tests/dense/counting_memory_resource.h`, `tests/dense/test_support.h` | drop: `generic/array` | Index aliases and array form of asc-cpp (CODING_STANDARD); `include/asc/expression` only as far as the dense headers need it |
| `foundation.linalg` | port | port: `include/asc/dense/blas.h`, `src/dense/blas.cc`, `src/dense/blas_level1.cc`, `tests/dense/blas_level1_test.cc`; drop: `src/dense/blas_level2.cc`, `src/dense/blas_level3.cc`, `tests/dense/blas_level2_test.cc`, `tests/dense/blas_level3_test.cc`, `src/dense/cuda`, `include/asc/sparse`, `src/sparse` | rewrite: `algebra/decomp.h`, `algebra/lapack.h`; drop: `algebra/blas.h`, `algebra/eigen.h`, `algebra/types.h` | BLAS level 1 only; neither reference has a tridiagonal solve, which is written from the mathematics; Eigen is not in `docs/dependencies.json` |
| `foundation.io` | port | port: `include/asc/core/io.h`, `src/core/io.cc`, `tests/core/io_test.cc`; drop: `include/asc/core/configuration.h`, `src/core/configuration.cc` | drop: `generic/utility/config.h`, `generic/utility/optparser.h`, `visualize` | JSON through nlohmann_json (ADR 0003); digests and provenance are written new |
| `foundation.metering` | port | port: `include/asc/utilities/timer.h`, `src/utilities/timer.cc`, `src/utilities/timer_internal.h`, `tests/utilities/timer_test.cc`, `tests/utilities/test_support.h` | drop: `generic/utility/timer.h` | Monotonic clock from asc-cpp; work counts and device measurement are written new |
| `foundation.records` | rewrite | none | none | The three contracts are IMCE's own (CTX-CONTRACTS, ADR 0005) |
| `foundation.sparse` | rewrite | rewrite: `include/asc/sparse`, `src/sparse` | rewrite: `generic/array/spmarray.h`, `generic/array/spmarray_impl.h`, `generic/array/spmindex.h`, `generic/array/spmiterator.h`, `generic/array/spmlayout.h` | Lead decision of 2026-12-23: new work copies no reference code; asc-cpp's sparse formats and Sparse BLAS and MdeCpp's sparse arrays are read for behaviour and test design; cuSPARSE is an optional provider |
| `foundation.random` | rewrite | rewrite: `include/asc/random`, `src/random` | drop: `random` | Engines, distributions and low-discrepancy sequences written new; asc-cpp is read for behaviour; MdeCpp's `random` is third-party material (section 3) |
| `foundation.fft` | rewrite | none | none | No counterpart; written from the mathematics; FFTW and cuFFT are optional providers |
| `kernels.mesh` | rewrite | none | rewrite: `mesh/grid.h`, `mesh/indexer.h`, `mesh/timeline.h`, `mesh/boundary_condition.h`; drop: `mesh/triangulation.h`, `mesh/graph.h`, `geometry` | 1D grids; triangulations and 2D geometry are outside v1.0 |
| `kernels.quadrature` | rewrite | none | rewrite: `integrate/orthotope_rule.h`, `integrate/quadrature.h`, `integrate/integration_rule.h`; drop: `integrate/lebedev_rule.h`, `integrate/lebedev_tables.h`, `integrate/sphere_rule.h`, `integrate/monte_carlo_rule.h`, `integrate/multi_level_integrator.h` | Gauss–Legendre and periodic trapezoidal rules; nodes and weights checked against independent computation |
| `kernels.algebra` | rewrite | none | rewrite: `algebra/decomp.h`, `odeint/implicit.h` | Newton iteration and convergence control are written from `docs/mathematics/` |
| `kernels.time` | rewrite | none | rewrite: `odeint/explicit.h`, `odeint/implicit.h`, `odeint/imex.h`, `odeint/exponential.h`, `odeint/splitting.h`, `tests/odeint` | Butcher tables from the cited papers (section 3); MdeCpp's order tests are read for test design |
| `kernels.space` | rewrite | none | rewrite: `simulate/domain.h`, `miniapps/poisson`, `miniapps/diffusion`, `miniapps/advection`; drop: `fem`, `functional` | 1D conservative finite differences and volumes; finite elements are outside the baseline |
| `kernels.phase_space` | rewrite | none | rewrite: `simulate/kinetic.h`, `simulate/state.h`, `miniapps/radiation`; drop: `functional/nonlinear.h` | The Maxwellian of `functional/nonlinear.h` belongs to BGK, an extension |
| `kernels.observe` | rewrite | none | rewrite: `analyze/metric.h`, `analyze/metric.cc`; drop: `analyze/finite_element_metric.h` | Discrete norms and integrals |
| `kernels.estimate` | rewrite | none | rewrite: `analyze/analyzer.h` | Observed-order computation only; the a posteriori estimators (E1–E5 of `docs/mathematics/error-and-cost.md`) have no counterpart |
| `kernels.multiscale` | rewrite | none | none | The 1D effective coefficient is written from `docs/mathematics/` |
| `kernels.stochastic` | rewrite | none | rewrite: `integrate/monte_carlo_rule.h` | Sampling estimators written new; MdeCpp's Monte Carlo rule is read for behaviour; polynomial chaos, random fields and sensitivity indices have no counterpart |
| `kernels.optimize` | rewrite | none | none | No counterpart |
| `solvers.common` | rewrite | none | none | Extracted from IMCE's own solvers at X1 |
| `solvers.ode` | rewrite | none | rewrite: `tests/odeint` | Relaxation problems of `docs/mathematics/benchmarks.md` |
| `solvers.elliptic` | rewrite | none | rewrite: `miniapps/poisson`, `miniapps/diffusion` | Heterogeneous diffusion |
| `solvers.evolution` | rewrite | none | rewrite: `miniapps/diffusion`, `miniapps/advection`, `simulate/scheme.h` | 1D reaction–diffusion |
| `solvers.kinetic` | rewrite | none | rewrite: `miniapps/radiation`, `simulate/kinetic.h`; drop: `miniapps/plasma`, `miniapps/vpfp` | Free transport and grey scattering; plasma and VPFP are extensions |
| `solvers.inverse` | rewrite | none | none | No counterpart |
| `engine.request` | rewrite | none | none | No counterpart |
| `engine.catalog` | rewrite | none | none | No counterpart |
| `engine.select` | rewrite | none | none | No counterpart |
| `engine.assess` | rewrite | none | none | No counterpart |
| `engine.run` | rewrite | none | none | No counterpart |
| `engine.record` | rewrite | none | none | No counterpart |

## 5. Rules for a node that copies

1. Copy only from a source listed as cleared in NOTICE, at the commit
   listed there, never a file it excludes, and only files this page marks
   `port` for the node's module (change the row to `port` first, or,
   outside the baseline modules, add the entry here first).
2. Line 2 of each copied or adapted file is `// Derived from
   REPOSITORY@COMMIT:PATH` (CODING_STANDARD 3.3), and the original
   copyright line is kept if there is one.
3. The node writes its entry to `notices/<CTX>.txt`, in the form of the
   entries under "Carried-over code" in NOTICE: source, commit, licence,
   the paths copied to, and the node (`docs/OS.md`, "Shared paths").
4. Third-party material inside a source (section 2; section 3, item 5)
   carries its own notice as well.

## 6. Reference code outside the baseline modules

Dropped for v1.0 because no baseline module consumes it; an extension node
that needs it adds a row first.

| Source | Paths |
|---|---|
| asc-cpp | `include/asc/random`, `src/random`, `data/random`, `include/asc/utilities/command_line.h`, `src/utilities/command_line.cc`, `tests/utilities/command_line_test.cc` |
| MdeCpp | `random`, `examples`, `benchmarks`, `config`, `CMakeLists.txt`, `Makefile` |

asc-cmake is already carried as `cmake/asc` (NOTICE, CTX-BUILD). asc-os,
MdeCpp and MdeMat are cleared but no baseline module ports from them;
asc-os is the model the development OS was written after, MdeCpp is read
under `rewrite` (section 3), and MdeMat is read for mathematics and MATLAB
export conventions.
