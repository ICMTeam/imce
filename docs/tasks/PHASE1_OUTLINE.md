# Phase 1 outline

ADR 0011 proposes this temporal slice under the vertical integration
policy of ADR 0009. M0.1 writes approved unit files from the
port map, provider decisions and measured P0 review capacity. Only S4.3
and S4.4 already have specifications. Estimates include implementation
and local verification. The final column is the evidence to specify.

| Window | Unit | Days | Depends on | Acceptance evidence |
|---|---|---:|---|---|
| W5–6 | F3.1 | 2 | M0.1 | CPU/CUDA design review covers layout, strides, ownership, borrow lifetime, copy, accessibility, device selection, completion errors and compilation of the L2 operator below |
| W5–6 | F3.2 | 2 | F3.1 | Same strided reduction and explicit copy on host and RTX 3060, including invalid space/shape, completion and the L2 operator oracle |
| W5–6 | S4.3 → S4.4 | 5 | See their unit files | Trusted PR scope and recovery fixtures |
| W7–8 | F1.1 | 3 | F3.2 | Owning arrays and borrowed views round-trip exact test patterns in both layouts |
| W7–8 | F1.2 | 2 | F1.1 | A dense provider operation matches a hand-computed small matrix on CPU and CUDA |
| W8 | F4.1 | 2 | F1.1 | Slice problem reader reproduces pinned input and rejects unresolved physical data |
| W9 | F5.1 | 2 | F4.1 | C++ writer emits S5.3 records for execution and pre-dispatch failure, readable in Python |
| W9–12 | I1.1 | 2 | F1.1, F4.1 | Generic forward Euler converges at order one at fixed scale and fails its stability predicate outside the interval |
| W9–12 | I1.2 | 2 | I1.1 | Generic backward Euler converges at order one and damps the stiff test mode with the expected factor |
| W9–12 | I1.3 | 2 | I1.2, F5.1 | L3 composes both schemes with the same ODE, initial data and both observation rules |
| W9–12 | I1.4 | 3 | I1.3 | Two cards and rule selection with a validated record and full-cost accounting |
| W9–12 | I1.5 | 2 | I1.4 | Compare the two real solves, exercise failure and replay, publish raw measurements |
| W13 | F7.1 | 2 | I1.5, F1.2, S4.4 | Hardening, architecture checks, CPU solve and CUDA conformance |
| W13 | M1.1 | 1 | F7.1 | Gate report and reviewed P2 units |

These 32 unit-days leave 13 of 45 working days for serial review,
integration, GPU access and rework. W5–6 has only one day of slack.
Arrange trusted GPU admission and reserve host time before W5. Keep W13 for hardening.
At M0 re-estimate both the critical path and the weekly peak load.
Move optional provider breadth before moving verification. F2 starts in
P2 before K3. F4 checkpoint/restart follows a solver consumer. F6 waits
for a calibrated E3 predictor and an approved E6 experiment.

## F3.1 execution contract and F3.2 validation

F3.1 specifies a forward spatial difference in L2. Its C++20 function
specialises the operator for double precision, takes two offset views
of the input and asks L1 to compute their scaled difference into a
distinct output view. The operator owns the mesh spacing and boundary
extent. Compile it once in the kernels target with the ordinary C++
compiler. Its public call uses a provider-neutral execution context.

L1 supplies the typed two-input linear combination and instantiates its
CPU loop and CUDA launch in foundation translation units. At execution
the context dispatches the compiled backend over views in the matching
memory space. The device completes before results are copied to host.
No L1 translation unit includes L2, and L2 needs no device annotations,
vendor headers or CUDA compilation. General arbitrary device callbacks
can wait for a demonstrated consumer.

F3.2 builds and calls the real L2 operator through the kernels target
with both contexts selected through the neutral device API. Keep
backend probes in L1 or its tests. With input [1, 2, 4, 8] and spacing 0.5 the three
forward differences must be exactly [2, 4, 8]. Require device-resident
input/output, evidence that the CUDA backend ran, explicit completion
and copy-back, the CPU-only build and passing layer checks. Keep the
original independent copy, reduction and invalid-space tests.

## M1 experiment

Use the relaxation problem, step restrictions, endpoint and initial-layer
observations, resource calibration and failure fixtures in [the benchmark
specification](../mathematics/benchmarks.md). M0.1 fixes the numerical
thresholds and host protocol before I1. F3.2 retains its spatial
operator as an early test of the CPU/CUDA interface.
