# 0016. Numerical providers

| | |
|---|---|
| Status | Accepted |
| Date | 2026-12-23 |
| Node | CTX-SCOPE-2 |
| Supersedes | none |

## Context

The lead's decision of 23 December 2026 (PLAN v3.0) puts dense
factorisations, eigenvalues, sparse algebra, FFT, HDF5 files and OpenMP
in scope, and says how: IMCE implements each capability itself first;
LAPACK, FFTW, HDF5, cuSOLVER, cuSPARSE and similar libraries come in only
as optional providers wrapped in `foundation`. This record decides those
providers.

The constraints are fixed elsewhere:

- `docs/OS.md` binding rule 6 and ADR 0012: only `foundation/` includes
  vendor headers, calls vendor APIs or manages device resources; a
  CPU-only build compiles every layer without any vendor toolkit and is
  required in CI.
- Binding rule 8 and ADR 0003: no dependency outside
  `docs/dependencies.json`; a library is adopted only when a node uses it.
- ADR 0001: everything in `imce` is Apache-2.0, so whatever IMCE
  distributes must allow that.
- R11: the periphery never changes numbers, so the choice of provider has
  to be visible in the record of a run.

## Options

1. **Require the libraries.** Fast and mature, but every build, the CI
   jobs and every user would need them, the CPU-only build would no longer
   be self-contained, and GPL code (FFTW) would enter the distributed
   binaries.
2. **No providers.** Simplest, but leaves the performance of tuned
   libraries unused for large dense, sparse and spectral problems.
3. **Optional providers behind IMCE implementations.** Every capability
   has an IMCE implementation, which defines the interface, is always
   built and is the reference for the provider's results. A provider is
   an alternative backend of the same interface, enabled at configure
   time.

## Decision

Option 3. The providers are:

| Provider | Kind | Licence | CMake option | Default | IMCE implementation without it | Node |
|---|---|---|---|---|---|---|
| LAPACK | host library | BSD-3-Clause (Reference LAPACK; any conforming implementation the user supplies) | `IMCE_WITH_LAPACK` | OFF | `foundation.linalg` dense factorisations, least squares, SVD and symmetric and general eigenvalues | CTX-F-FACTOR |
| cuBLAS | CUDA Toolkit library | NVIDIA CUDA Toolkit EULA (taken from the user's toolkit, not redistributed) | `IMCE_WITH_CUBLAS` | OFF | `foundation.linalg` BLAS levels 2 and 3 on host and through `ParallelFor` on the device | CTX-F-BLAS23 |
| cuSOLVER | CUDA Toolkit library | NVIDIA CUDA Toolkit EULA (taken from the user's toolkit, not redistributed) | `IMCE_WITH_CUSOLVER` | OFF | `foundation.linalg` factorisations on the host, with data moved by the runtime | CTX-F-FACTOR |
| cuSPARSE | CUDA Toolkit library | NVIDIA CUDA Toolkit EULA (taken from the user's toolkit, not redistributed) | `IMCE_WITH_CUSPARSE` | OFF | `foundation.sparse` formats and Sparse BLAS on host and through `ParallelFor` on the device | CTX-F-FACTOR |
| FFTW | host library | GPL-2.0-or-later | `IMCE_WITH_FFTW` | OFF | `foundation.fft` transforms on the host | CTX-F-FFT |
| cuFFT | CUDA Toolkit library | NVIDIA CUDA Toolkit EULA (taken from the user's toolkit, not redistributed) | `IMCE_WITH_CUFFT` | OFF | `foundation.fft` transforms through `ParallelFor` on the device | CTX-F-FFT |
| HDF5 | host library | BSD-3-Clause-style HDF5 licence | `IMCE_WITH_HDF5` | OFF | `foundation.io` array, field, mesh and checkpoint files in IMCE's own binary and JSON formats | CTX-F-DATAIO |
| OpenMP | compiler runtime | GCC: GPL-3.0 with the GCC Runtime Library Exception; LLVM: Apache-2.0 with LLVM exception | `IMCE_WITH_OPENMP` | OFF | `foundation.runtime` serial host execution of `ParallelFor` and `ParallelReduce` | CTX-F-EXEC-2 |

The Node column names the provider's owning node: the context that
implements the provider and its parity test (rule 3). It builds the named
module, or extends it in a subdirectory of the output of an input that
builds it, which keeps the module. cuSPARSE is such an extension: by the
lead decision of 24 December 2026 CTX-F-FACTOR wires it in
`foundation/sparse/cusparse`, inside `foundation.sparse` of CTX-F-SPARSE.

The rules for every provider:

1. **Optional.** The default of every option is OFF. A build with every
   option OFF configures, builds and passes the full test suite of every
   layer, on the CPU and, with CUDA, on the device. CI keeps such a job.
2. **Behind the IMCE implementation.** The IMCE implementation is always
   compiled. The provider implements the same `foundation` interface;
   kernels, solvers and the engine never name a provider. Only
   `foundation/` includes a provider's headers or links it (binding
   rule 6, ADR 0012).
3. **Parity.** The owning node tests the provider against the IMCE
   implementation on the same inputs, with tolerances derived from the
   algorithms' error bounds and stated in its claims, and records both
   paths in its evidence. Expected values still come from independent
   references (binding rule 2).
4. **Visible.** The run record names the providers built in and the one
   used for each call class, so two runs that differ only in provider can
   be told apart (R11). Selection is by the build and an explicit
   configuration key; the default is the provider when it is built in.
5. **Dependency record.** The node that wires a provider adds its entry to
   `docs/dependencies.json` (name, minimum version, licence, consumer,
   how it is found) before the first build that uses it (binding rule 8,
   ADR 0003). This record adds none. CUDA libraries are found in the CUDA
   Toolkit already required by ADR 0012 and are never fetched or vendored.
6. **Licences of distributed binaries.** IMCE's release artifacts (H4)
   are built with FFTW OFF: FFTW is GPL-2.0-or-later, and a binary that
   links it is covered by the GPL, which ADR 0001 does not allow for IMCE's
   distribution. A user may enable it in their own build; the configure
   step then prints that the resulting binaries are subject to the GPL.
   The CUDA libraries are linked dynamically from the user's toolkit and
   not redistributed. The other providers' licences allow distribution
   with an Apache-2.0 work, with their notices (H2 audits them).

## Rationale

Option 3 keeps the CPU-only build self-contained, as binding rule 6
requires, and gives every provider an independent implementation to be
checked against. It matches the lead's decision and keeps vendor code in
the one layer allowed to hold it. The FFTW restriction follows from ADR
0001, and the dynamic linking of the CUDA libraries follows from the CUDA
Toolkit EULA, which permits redistribution only of listed runtime files.

## Review

Independent review of CTX-SCOPE-2 (`research/evidence/`, review records of
the node).

## Risks

- A provider and the IMCE implementation can differ in rounding and in
  the order of reductions. Rule 3 bounds the difference; it does not make
  results bit-identical, and the run record (rule 4) says which path ran.
- Tuned libraries may be faster than the IMCE implementations by large
  factors. Benchmarks (CTX-F-PERF) report both paths so that selection
  can use measured cost (R10).
- Vendor licences change. H2 re-reads them before the release.

## Consequences

- CTX-F-FACTOR, CTX-F-BLAS23, CTX-F-FFT, CTX-F-DATAIO and CTX-F-EXEC-2
  implement their capability first and add the provider in the same node,
  behind its option, with a parity test. CTX-F-SPARSE implements
  `foundation.sparse` without cuSPARSE; CTX-F-FACTOR adds the cuSPARSE
  provider and its parity test as an extension of that module.
- `docs/capabilities.yaml` names each capability's providers;
  `tests/capabilities/check_providers.py` keeps those names equal to this
  record.
- Kernels that need a factorisation, a transform or a sparse product call
  `foundation` and gain the provider without change.
