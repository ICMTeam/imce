# Phase 1 outline

Planned under accepted ADR 0009. M0.1 writes the approved unit files from the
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
| W9–12 | I1.1 | 2 | F1.1, F4.1 | L2 upwind transport converges at first order for translated smooth data |
| W9–12 | I1.2 | 2 | I1.1 | L2 Lax–Wendroff converges at second order under the same refinement |
| W9–12 | I1.3 | 2 | I1.2, F5.1 | L3 composes both schemes with the same physical data, moment and evaluation time |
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

Use the grey two-direction free-streaming problem on the periodic unit
interval, velocities −1 and +1 with weights 1/2 each, speed one, zero
absorption, scattering and source. Both initial intensities are
$1+\tfrac12\cos(2\pi x)$. Translation gives the exact density and its
cosine moment at time $t$,

$$
\rho=1+\tfrac12\cos(2\pi x)\cos(2\pi t),\qquad
J=\int_0^1\rho\cos(2\pi x)\,dx=\tfrac14\cos(2\pi t).
$$

At $t=1/8$ compare the computed moment with $\sqrt{2}/8$. Use the
absolute scalar error with target 0.001, periodic grids of 32, 64, 128 and
256 cells and CFL 1/2. These choices give integral step counts and avoid
the exact-shift CFL of one. Use point samples at cell centres, composite
midpoint quadrature for $J$ and double precision. Check spatial error against
the translated intensities as well. M0.1 fixes order bands and the
floating-point allowance before implementation.

A pre-implementation check of this test uses the Fourier mode
$\theta=2\pi/N$. For positive velocity and $r=1/2$, the one-step
amplification factors are $1-r(1-e^{-i\theta})$ and
$1-ir\sin\theta+r^2(\cos\theta-1)$. Negative velocity gives their
conjugates. After $N/4$ steps the discrete moment is
$\mathrm{Re}(G^{N/4})/4$. At 32 cells the implied absolute errors are
about 0.006696 and 0.000616, respectively. At 256 cells both meet the
tolerance in exact arithmetic. This checks that the proposed candidate
set exercises the selector. The gate requires actual timed solves.

Propose a ten-second total cap and 256 MiB peak host memory on the
designated CPU test host. These limits are provisional. Calibrate on that
host using separate inputs and record the approved values before trials.
Use separate calibration inputs and resolutions (48, 96 and 192 cells)
for a rule-based error/work estimate. Select the
lowest predicted time among candidates meeting tolerance and resources.
Run the chosen candidate and assess the exact QoI. In the benchmark
also run every candidate independently to identify the cheapest tested
feasible choice. Keep those comparator timings separate from the cost of
one user request. A record includes selection, trial, execution and
assessment time. Allow at most one retry within the remaining budget.
Run a restrictive memory case that rejects both strategies before
dispatch, a case with no admissible error assessment and a replay.
Add a binding time-limit fixture with a controlled monotonic clock that
charges selection and a trial before dispatch. Measure production cost
with a real clock. Report median and dispersion over repeated independent
requests, timer resolution and any indistinguishable timings. Keep the
whole M1 problem group out of the independent learning test set.
