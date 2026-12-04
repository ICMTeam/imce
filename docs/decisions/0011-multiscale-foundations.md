# 0011. Temporal and spatial multiscale foundations before kinetic applications

| | |
|---|---|
| Status | Proposed |
| Date | 2026-12-04 |
| Unit | S0.1 |
| Supersedes if accepted | ADR 0001 decision 8 in part, and the kinetic-first experiments, timing and application breadth of ADR 0009 |

## Context and problem

At `eba8949` the M1 transport slice exercises space, time, angular
moments and the selector together. The M2 scattering gate adds
relaxation and a diffusion limit. Neither isolates the choice of time
integrator or the error of replacing a heterogeneous material by an
effective one. Three application families then share a single solver phase.

## Options

| Route | What it establishes | Cost |
|---|---|---|
| Keep the accepted kinetic slice | Early domain result | Errors in time, space and phase space enter together |
| Add separate solvers to the existing plan | Broad coverage | Duplicates integration and exceeds the review envelope |
| Replace the early slices with ODE and elliptic problems | Independent tests of each axis through the same engine | Moves kinetic validation later and narrows the release |

## Proposed decision and rationale

Use one constrained strategy selector for four successive experiments.
First test time integration and layer resolution against an exact ODE.
Then test spatial resolution and a justified homogenised alternative
against a finite-scale elliptic reference. Combine both axes on one
manufactured evolution PDE before introducing kinetic state and moments.
Reuse the four targets, execution boundary, vertical delivery, rules,
per-target evidence and full cost accounting of ADR 0009.

In ADR 0009's Verification section, move the M1 cosine-moment test and
the M2 explicit/IMEX/AP comparison to M4. Replace the former M1/M2 gate
criteria with the temporal and spatial experiments in PLAN sections 7–8
and 11. Keep M0 CUDA admission, M1 backend conformance, M2 numerical
parity and independent policy evaluation at M4/H1.

The proposed change to decision 8 broadens the engine's mathematical
focus. BGK remains the gas model. Retain the reviewed kinetic oracles
and choose one representative grey scattering application for the
release. Further radiation, plasma and BGK solvers require spare capacity
and lead approval. The existing kinetic–fluid exclusion still applies.

## Consequences and risks

S5 needs family-conditional domains and a way to distinguish a physical
model from its numerical approximation. S7 must expose initial-layer and
local-gradient errors. A coupled case could grow into another application.
Limit M3 to one 1D manufactured problem. A late kinetic integration leaves
little time for repairs. Freeze kinetic references at M0 and retain a P4
hardening week. PLAN sections 7–8 and 11 own the dates, staffing and cuts.

## Verification

Trace all four families through S5.1–S5.3. Re-derive the oracles in
[the benchmark specification](../mathematics/benchmarks.md) and check
the S7.1 catalogue against the gate evidence. Before implementation the
lead must decide this proposal, the range of release applications and,
separately in S5, the mathematical contracts. Accepted ADRs remain the
baseline until a replacement is approved.
