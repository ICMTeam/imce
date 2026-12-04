# Phase 1 outline

| | |
|---|---|
| Status | Proposed. Unit M0.1 turns it into unit files, after the port map exists. |
| Phase | P1, foundation interface, W5 to W13, 4 January to 7 March 2027 |

A first split of packages F1 to F7 into units, so that the load of Phase 1
can be seen before it starts. The sizes are estimates made before the
reference code was counted (unit S6.1). They are not commitments, and no
unit here may start: a unit needs its file, its specification and its
acceptance tests first.

| Unit | Title | Days | Source |
|---|---|---|---|
| F1.1 | Status, result, contracts and index types | 2.5 | asc-cpp core |
| F1.2 | Memory resources, buffers and the serial execution context | 2.5 | asc-cpp core |
| F1.3 | Expression protocol, dense arrays, layouts and views | 3 | asc-cpp expression, dense |
| F1.4 | Dense BLAS interface, reference implementation, CPU provider | 2.5 | asc-cpp dense; ADR 0003 |
| F1.5 | Factorisations and dense solves through the provider | 1.5 | New, on ADR 0003 |
| F1.6 | FFT interface and CPU provider | 1.5 | New, on ADR 0003 |
| F1.7 | Speed baselines and the module document | 1 | New |
| F2.1 | Sparse storage and conversions | 2 | asc-cpp sparse |
| F2.2 | Sparse BLAS and sparse–dense products | 1.5 | asc-cpp sparse |
| F2.3 | Direct solver interface and CPU provider | 1.5 | New, on ADR 0003 |
| F2.4 | Krylov solver interface, with CG and GMRES against reference systems | 2 | MdeCpp algebra, MdeMat |
| F3.1 | Execution interface: spaces, policies, parallel loops and reductions | 3 | New; asc-cpp execution, MdeCpp `forall` as references |
| F3.2 | CPU threads back end | 2 | New |
| F3.3 | CUDA back end: device memory, transfers, kernels | 3 | New; asc-cpp CUDA parts if their tests pass |
| F3.4 | GPU providers for dense, sparse and FFT | 3 | New, on the CUDA Toolkit |
| F3.5 | CPU and CUDA parity suite for everything in F1 and F2 | 2 | New |
| F4.1 | Configuration files and their validation | 1.5 | asc-cpp core configuration |
| F4.2 | HDF5 checkpoints and restart | 2.5 | New |
| F4.3 | Field output for visualisation tools | 1.5 | New |
| F4.4 | Structured mesh import and the reference-data reader | 1.5 | New |
| F5.1 | Run record writer and system probes | 2 | New, on the S5.3 schema |
| F5.2 | Dataset export and loading in Python | 1.5 | New |
| F6.1 | Inference runtime interface and CPU provider | 2.5 | New, on ADR 0003 |
| F6.2 | CUDA inference and zero-copy tensors | 2 | New |
| F6.3 | Python bindings and the round trip: record, train, infer | 2.5 | New |
| F7.1 | Hardening: sanitisers, static analysis, documentation build | 2 | |
| F7.2 | Module documents, changelog, release `foundation v0.1` | 1.5 | |
| M1.1 | Gate M1 evidence and Phase 2 units | 1.5 | |

## Load against the timetable

| Package | Weeks in PLAN.md | Days available at five a week | Days proposed |
|---|---|---|---|
| F1 | W5–W6 | 10 | 14.5 |
| F2 | W6–W7 | shared with F1 and F3 | 7 |
| F3 | W7–W9 | 15 | 13 |
| F4 | W9–W10 | 10 | 7 |
| F5 | W10 | shared with F4 | 3.5 |
| F6 | W11–W12 | 10 | 7 |
| F7 | W13 | 5 | 3.5 |
| M1 | W13 | shared with F7 | 1.5 |
| Total | nine weeks | 45 | 57.5 |

The proposal is 57.5 unit-days in 45 working days. As in Phase 0, it fits
only with two units in flight for most of the phase. F1 is the tightest:
14.5 days against two weeks, because everything later waits for the arrays.
If S6.1 shows the asc-cpp modules port faster than estimated, F1 shrinks;
if not, F1.5 and F1.6 are the units to move behind F2.

GPU performance tuning beyond the hot loops is not in this outline. It is
the first item of the stretch list (PLAN.md section 11).
