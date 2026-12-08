# 0012. CPU/CUDA hybrid execution architecture

| | |
|---|---|
| Status | Proposed |
| Date | 2026-12-04 |
| Unit | S0.2 (draft); S0.3 (toolchain evidence) |
| Supersedes if accepted | PLAN section 5.2, third rule; the CUDA gate and parity wording of ADR 0009 and PLAN section 10 |

## Context

- PLAN 5.2 at `b5df06b`: "`foundation/` is the only place that may
  contain CUDA-specific or vendor-specific code."
- `docs/CODING_STANDARD.md` lines 161–162 at `b5df06b`: kernels "are
  written once against the execution interface of L1 and run on CPU and
  CUDA from the same source".
- `docs/tasks/PHASE1_OUTLINE.md` line 47 at `b5df06b`: "L2 needs no
  device annotations, vendor headers or CUDA compilation".
- Taken together, every device-executable algorithm (stencils, upwind
  fluxes, gathers, phase-space reductions, collision solves) would have
  to become an L1 primitive. L1 would grow into a kernel library and
  change every week (PLAN risk 4).
- MdeCpp writes device loops as lambdas through portable macros
  (`../imce-refs/MdeCpp/generic/device/forall.h`, lines 64–125 at the
  pinned commit in `docs/references.lock`).
- PLAN 10 at `b5df06b` requires "CPU and GPU parity: every kernel and
  solver passes the same tests on both". For a scalar ODE and a 1D
  tridiagonal solve a GPU path costs test surface and gives no benefit.

## Options

| Option | For | Against |
|---|---|---|
| A · Fixed L1 primitives only | Simplest compile model; all CUDA in L1 | Every new device algorithm changes L1; gathers and fluxes do not fit |
| B · Portable parallel execution in every layer | Algorithms stay where their mathematics lives | Device compilation spreads; needs clear rules |
| C · Both: fixed primitives plus portable execution exported by L1 | Mature operations stay primitives; new algorithms use portable loops | Two mechanisms to document and test |

## Decision (proposed: option C)

1. `foundation/` is the only place that may include vendor headers,
   call vendor APIs, manage device resources or launch device execution.
2. Other layers may define device-callable function objects only through
   the portable annotations and the `ParallelFor`/`ParallelReduce`
   interfaces that `foundation` exports. Their translation units may then
   be compiled by the device compiler.
3. A CPU-only build compiles every layer without any vendor toolkit. It
   is a required configuration in CI.
4. Ownership, borrowed views, asynchronous completion, error propagation
   at synchronisation, scalar types and precision limits are explicit.
   No implicit synchronisation and no implicit device copy.
5. Algorithms live in the module that owns their mathematics
   (`docs/architecture/README.md`). Mesh topology is not moved into
   `foundation` to avoid device compilation.
6. Device parity is required only for paths a method card declares as
   device-capable. This item and the table below take effect only on
   acceptance; until then PLAN 10 requires parity for every kernel and
   solver:

   | Gate | Requirement |
   |---|---|
   | M0 | The CUDA build path configures and builds; the lead runs the GPU tests by hand on a reviewed SHA |
   | M1 | Prototypes A and B below agree on CPU and CUDA; family A is CPU only |
   | M2 | Family B is CPU first; no CUDA tridiagonal solve is required |
   | M3 | Family C keeps one declared device-resident numerical path |
   | M4 | The released kinetic paths pass the same tests on CPU and CUDA |

7. Two conformance prototypes (specified in F3):

   | Prototype | Content | Exact oracle |
   |---|---|---|
   | A · fixed primitive | An L2 forward difference computed by an L1 linear-combination primitive | Input `[1, 2, 4, 8]`, h = 0.5 → `[2, 4, 8]` |
   | B · upper-layer gather | An L2 periodic linear interpolation at per-point departure points, executed through L1 `ParallelFor` | Grid x = 0, 1, 2, 3 (period 4), u = `[0, 2, 4, 6]`, shifts s = `[0.25, 0.5, 1.25, 2.0]`, values at x − s → `[1.5, 1.0, 1.5, 2.0]` |

   All data in B are exactly representable in binary, so CPU and CUDA
   must agree bit for bit. Both prototypes show device execution, buffer
   lifetime, rejection of access from the wrong memory space, explicit
   completion and copy-back, and a passing CPU-only build.

The third-party question (keep and tidy the asc-cpp/MdeCpp mechanism,
Kokkos or RAJA) is decided separately in ADR 0003 (S1.2) after a small
prototype of B on the RTX 3060 toolchain. This record approves no
third-party dependency.

## Conditions for acceptance

- S0.3 compiles prototype B's translation-unit layout with the ADR 0002
  toolchain (CUDA 13.3, GCC 15) in a CUDA build and in a CPU-only build,
  and reports the commands and outputs. It need not run on the GPU.
  S0.3 specifies the compile-only method and the source location
  `foundation/prototypes/adr0012/`. The build logs belong in
  `docs/decisions/0012-evidence/`. The lead must identify and authorise
  the worker before admission (S0.3 hold) for every configure, build
  and CPU run of its unreviewed code;
  a device run is the lead's, on the reviewed head SHA (PLAN 4.3).
- Decided under ADR 0015 from the S0.3 evidence: Claude proposes,
  Codex's independent review verifies the rule text of items 1–3 and the
  gate table.

## Consequences

When accepted, in one documentation PR:

| Location | Change |
|---|---|
| PLAN 5.2, `CLAUDE.md`, `AGENTS.md`, PLAN 9.3 | Replace the CUDA rule with items 1–3 |
| `docs/CODING_STANDARD.md` section 3.9 | Name the portable annotations and the CPU-only requirement |
| PLAN 10 | Replace "every kernel and solver" parity with item 6 |

Already specified against this record, and blocked on it:
S1.2 (the portable-layer comparison builds prototype B with CUDA),
S3.1 (kernels may enable the device language in a CUDA build), S3.2
(rule A3 forbids vendor headers, vendor API calls and launch syntax
outside `foundation/`), S3.4 and F3.

## Verification

- S3.2 fixtures: a kernels file that uses the exported annotation passes;
  one that includes a CUDA header, calls `cudaMalloc` or uses `<<<` fails.
- CI builds the CPU-only preset on every PR.
- F3.2 evidence shows both prototypes on CPU and on the RTX 3060 at a
  lead-authorised SHA.
