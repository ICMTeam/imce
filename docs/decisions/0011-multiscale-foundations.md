# 0011. Temporal and spatial multiscale foundations before kinetic applications

| | |
|---|---|
| Status | Accepted |
| Date | 2026-12-04 |
| Unit | S0.2 |
| Supersedes | ADR 0001 decision 8 in part; ADR 0009 in part (see Decision) |

## Context

At `eba8949` the M1 transport slice exercised space, time, angular
moments and the selector together, and the M2 scattering gate added
relaxation and a diffusion limit. Neither isolated the choice of a time
integrator or the error of replacing a heterogeneous medium by an
effective one. S0.1 (PR #3, merged as `b5df06b`) rewrote the plan to an
ODE → elliptic → evolution → kinetic sequence but left this record
`Proposed`. The plan therefore described two roadmaps at once
(`docs/PLAN.md` lines 27–31 at `b5df06b`).

On 4 December 2026 the lead endorsed the final architecture baseline
(local file `IMCE-final-architecture-and-roadmap.md`, sections 1, 9 and
13, decision D1) and commissioned planning unit S0.2 to record it.

## Options

| Route | For | Against |
|---|---|---|
| Keep the accepted kinetic slice | Early domain result | Errors in time, space and phase space enter together |
| Add separate solvers to the kinetic plan | Broad coverage | Duplicates integration and exceeds the review envelope |
| ODE, then elliptic, then evolution, then kinetic | Each axis is tested alone through the same engine | Kinetic validation moves to M4; the release narrows |

## Decision

1. The mathematical sequence of v1.0 is
   ODE → elliptic PDE → spatiotemporal evolution PDE → kinetic PDE.
   Its release baseline is one assessed computation per family:

   | Family | Gate | Baseline problem |
   |---|---|---|
   | A · temporal | M1 | Scalar relaxation ODE with an initial layer |
   | B · spatial | M2 | 1D heterogeneous elliptic diffusion with a periodic coefficient |
   | C · spatiotemporal | M3 | 1D manufactured reaction–diffusion with independent scales |
   | D · kinetic | M4 | Periodic free transport and grey two-direction scattering |

   [The benchmark specification](../mathematics/benchmarks.md) defines
   the problems and their independent references.
2. Decision 8 of ADR 0001 ("Focus: kinetic simulation") is superseded in
   part: the engine's focus is multiscale computation in the four
   families above. Kinetic simulation is the fourth family and the
   long-term application domain. BGK remains the gas model. The
   kinetic–fluid coupling exclusion (decision 9) is unchanged.
3. In ADR 0009 the following are superseded: the M1 cosine-moment test
   and the M2 explicit/IMEX/AP comparison move to M4; "keep the existing
   application scope" becomes the single grey scattering application
   above. The rest of ADR 0009 stands: four targets, vertical delivery,
   rules before learning, per-target evidence and whole-request cost.
4. Frequency-dependent radiation, VP, VPFP and BGK keep their catalogue
   entries as extensions. They need spare capacity and lead approval.
5. No gate requires a method switch. A gate requires an admissible
   selection within the searched set, a posteriori error evidence and
   honest cost accounting.

The lead accepted this record by commissioning S0.2. It takes effect
when the lead merges the S0.2 pull request. Until then `main` keeps
the text at `b5df06b`.

## Consequences

- `docs/PLAN.md` describes one roadmap. The text at `eba8949` is history.
- S5 contracts carry family-specific fields only when a family's first
  consumer needs them.
- S7 exposes initial-layer, local-gradient and intermediate-regime errors.
- Kinetic references (D1, D2) are frozen at M0 so that the late kinetic
  phase does not wait for them. P4 keeps a hardening week.
- The execution model (ADR 0012), applications (ADR 0013) and AI
  (ADR 0014) are separate decisions.

## Verification

- `docs/PLAN.md` section 3 and the roadmap (since replaced by `research/` and [OS.md](../OS.md)) name
  the four families and gates above, and no other roadmap.
- `tools/check_tasks.py` treats 0011 as `Accepted`; units that need it
  can start once their other blockers clear.
- A reviewer re-derives the four oracles in `benchmarks.md` before S7.4.
