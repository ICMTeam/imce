# Phase 1 outline

A first proposal of the Phase 1 units under ADRs 0009, 0011 and (once
accepted) 0012. M0.1 writes the approved unit files from the port map,
provider decisions and measured P0 throughput. Only S4.3 already has a
specification. Estimates include implementation and local verification.
[The roadmap](../roadmap/README.md) holds the totals and critical path.

## N track (W5–W13)

| Window | Unit | Days | Depends on | Modules | Acceptance evidence |
|---|---|---:|---|---|---|
| W5–6 | F3.1 | 2 | M0.1 | `foundation.runtime` | Design review: ownership, borrowed views, memory spaces, completion and error propagation, explicit copy, the annotation and `ParallelFor`/`ParallelReduce` interfaces of ADR 0012 |
| W5–6 | F3.2 | 3 | F3.1 | `foundation.runtime`, `foundation.array` | Prototypes A and B of ADR 0012 on CPU and RTX 3060: exact oracles, bitwise agreement for B, wrong-space access rejected, explicit completion and copy-back, CPU-only build |
| W5 | S4.3 | 1 | M0.1, S4.1 | — | Baseline-side scope fixtures |
| W7–8 | F1.1 | 3 | F3.2 | `foundation.array` | Owning arrays and views round-trip exact patterns in both layouts |
| W8 | F4.1 | 2 | F1.1 | `foundation.io`, `foundation.records` | Reads the S5.1 fixtures; rejects the invalid ones with the same messages as the schema checker |
| W9 | F5.1 | 2 | F4.1 | `foundation.records` | Writes S5.3 records for execution and pre-dispatch failure, valid under `check_contracts.py` |
| W9–12 | I1.1 | 2 | F1.1, F4.1 | `kernels.time` | Forward Euler: order one at fixed scale; stability predicate rejects Δt/ε > 2 |
| W9–12 | I1.2 | 2 | I1.1 | `kernels.time`, `kernels.algebra` | Backward Euler with scalar Newton: order one; damping factor 1/(1 + r) |
| W9–12 | I1.3 | 1.5 | I1.1 | `kernels.time` | Heun–Euler 2(1): order two; embedded difference matches the formula on a test with known local error |
| W9–12 | I1.4 | 2 | I1.2, I1.3, F5.1 | `solvers.ode`, `kernels.observe` | `solvers/ode` composes the three schemes on benchmark A with both observation rules; usable without the engine |
| W9–12 | I1.5 | 3 | I1.4 | `kernels.estimate` | Global step doubling on the observation set with the pointwise sampled-max metric and the equal-peak counterexample of benchmarks.md A; embedded local control; effectivity per regime and false successes on S7.4 references, calibration disjoint from test |
| W9–12 | I1.6 | 3 | I1.5 | `engine.request`, `engine.catalog`, `engine.select`, `engine.assess` | Three cards, rule selection on the work model, assessment from posterior evidence only, record |
| W9–12 | I1.7 | 3 | I1.6 | `engine.run`, `engine.record` | Comparison with the lowest-work feasible option, failure fixtures, replay, CLI with `--job-dir`, step observer and event sink; observer on/off gives bitwise-equal numbers; event cost measured |
| W13 | F7.1 | 2 | I1.7, F3.2, S4.3 | — | Hardening: architecture checks, CPU solve, CUDA prototypes on a lead-run log |
| W13 | M1.1 | 1 | F7.1 | — | Gate report and reviewed P2 units |

32.5 unit-days. F1.2 (dense provider) is removed: it has no M1 consumer.

## P track (W12–W16, PC1)

Specified in M0.1 and approved at M0. Each unit names ADR 0013 (W) or
0014 (A) in `needs_decisions` and starts in W12 once it is accepted.

| Unit | Days | Depends on | Acceptance evidence |
|---|---:|---|---|
| W1.1 | 2 | I1.7 | Local service on 127.0.0.1: create job from a validated spec, run the CLI as a subprocess, SSE stream with resume, cancel, read record |
| W1.2 | 3 | W1.1 | Page: form, live u(t), strategy and evidence panel, replay; no build tool, no new dependency |
| W1.3 | 1.5 | W1.2 | CLI/web identity of strategy, steps and verdict; slow client; long-job streaming; cancel and reconnect |
| A1.1 | 2 | I1.7 | Provider-neutral adapter, read-only tool protocol, test double |
| A1.2 | 2 | A1.1, W1.2 | Specification drafts with assumptions and missing items; record explanations citing fields; assistant panel |
| A1.3 | 1.5 | A1.2 | Failure paths, AI off, data-boundary checks, one real demonstration with its record |

12 unit-days.

## M1 experiment

Use the relaxation problem, observations, candidates (FE, BE,
Heun–Euler 2(1)), estimators and failure fixtures in [the benchmark
specification](../mathematics/benchmarks.md) and the rules of
[error-and-cost.md](../mathematics/error-and-cost.md). M0.1 fixes the
tolerances, step ladders, calibration split and host protocol before I1.
No method switch is required.
