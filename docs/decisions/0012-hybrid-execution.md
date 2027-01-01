# 0012. CPU/CUDA hybrid execution architecture

| | |
|---|---|
| Status | Accepted |
| Date | 2026-12-04 (proposed); 2026-12-10 (accepted, node CTX-EXEC-MODEL) |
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

## Decision (accepted: option C)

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
   device-capable. This item and the table below take effect with this
   acceptance and replace the earlier requirement of parity for every
   kernel and solver:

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

## Evidence and acceptance

The decision was taken from the prototypes in `foundation/prototypes/adr0012/`
(node CTX-EXEC-MODEL). The lead authorised this node's configure, build,
CPU and device runs on 2026-12-10; under `docs/OS.md` each run is kept as a
result record bound to its commit and tested content
(`research/evidence/EVD-EXEC-*`), and an independent review of the node
verifies items 1–3, the gate table and those records before the node is
glued. The records replace the separate log directory and the S0.3 hold
named in the draft.

What the prototypes showed in the decision run (historical environment: the `cpu-debug` preset, CUDA 13.3, GCC 15, the RTX 3060; the current re-verification environment is the one the records cited by CLM-EXEC-PROTOTYPE name):

| Item | How |
|---|---|
| 1 | The CUDA runtime is called, device memory managed and kernels launched only in `include/imce/adr0012/exec.h` and `src/exec.cc`, which stand for foundation's execution interface. |
| 2 | `upper/` stands for a layer above foundation: prototype A uses the fixed primitive `LinearCombination`, prototype B a gather written as an `IMCE_HOST_DEVICE` lambda run through `ParallelFor`. In the CUDA build nvcc compiles these translation units; the test `upper_is_vendor_free` scans them with a conservative textual check of exactly these spellings (the only include accepted is a whole `#include` line naming a listed C++ standard header, an `imce/` header or a file beside it, and any other line holding `#include` is refused; no identifier starting with `cuda`, `cu[A-Z]`, `cublas`, `cufft`, `curand`, `cusparse`, `cusolver`, `cupti`, `cudnn`, `nccl`, `nvrtc`, `nvtx` or `nvml`; no identifier starting with `__` beyond a short standard list, so no CUDA qualifier; no launch syntax), and one fixture per kind shows the check refuses exactly its marked lines; the scan covers only these spellings. |
| 3 | In the IMCE build (`cpu-debug`, GCC 15 and Clang 21, no CUDA toolkit used) the same sources build and pass on the host; device requests return `unavailable`. |
| 4 | `Buffer` owns memory in one space and `View` borrows it with its space; data move only through `Copy`, which synchronises the device after the transfer; a device `ParallelFor` returns before completion and `Fence` waits and reports device errors; a view from the wrong space, host access to device memory and copies of unequal size are rejected; the scalar is `double`. |
| 7 | With CUDA 13.3 (host compiler GCC 15, sm_86) on the RTX 3060 both prototypes give the exact oracles bit for bit on host and device, after explicit completion and copy-back; `--require-device` makes a missing device a failure. |

Limits of the prototype: the space check works at the interface (the views
a call lists, `Buffer::HostData`, copies); `View::operator[]` does not
check the space, so host code that subscripts a device view directly, or
a device loop body that dereferences a host pointer it captured outside a
listed view, is not detected. Error
propagation is shown for the paths the test exercises (rejections at the
interface); no failing device launch is provoked. Performance is excluded.

## Consequences

- The layer rule is updated: `docs/OS.md` binding rule 6, which every
  brief compiles, now states items 1–3 in place of "CUDA and vendor code
  live only in `foundation/` until ADR 0012 decides otherwise" (node
  CTX-OS, re-verified for this change). `docs/CODING_STANDARD.md` 3.9
  (kernels written once against the execution interface of L1, no device
  `#ifdef` outside `foundation/`) agrees with items 1–3 and is not changed;
  no node owns it. `docs/PLAN.md` states that only foundation calls vendor
  libraries (ADR 0012); binding rule 6 is the fuller execution-layer rule
  (the PLAN 5.2 and PLAN 10 wording quoted above is from `b5df06b`).
- `research/interfaces/execution.json` records the memory spaces, the
  primitives, the annotation and the device-code location rule. The
  runtime node (CTX-F-RUNTIME) and the CUDA prototypes node
  (CTX-CUDA-PROTO) must match it.
- Parity is required (item 6) for the paths declared device-capable,
  including the released kinetic and phase-space transport paths at M4.

Already specified against this record, and unblocked by it:
S1.2 (the portable-layer comparison builds prototype B with CUDA),
S3.1 (kernels may enable the device language in a CUDA build), S3.2
(rule A3 forbids vendor headers, vendor API calls and launch syntax
outside `foundation/`), S3.4 and F3.

## Verification

- S3.2 fixtures: a kernels file that uses the exported annotation passes;
  one that includes a CUDA header, calls `cudaMalloc` or uses `<<<` fails.
- CI builds the CPU-only preset on every PR.
- F3.2 evidence shows both prototypes on CPU and on a GPU (in the decision
  run the RTX 3060; now the GPU the device record names) at a
  lead-authorised SHA.
- Here: `ctest` runs `imce.foundation.prototypes.adr0012*` in every CPU
  preset; the device result is recorded from the stand-alone CUDA build of
  `foundation/prototypes/adr0012` (see its `CMakeLists.txt`).
