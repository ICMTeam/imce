# IMCE Plan

**Thirteen weeks to IMCE v1.0, the intelligent multiscale computing engine.**

| | |
|---|---|
| Version | v2.0, 8 December 2026: the full v1.0 scope compressed from 52 to 13 weeks |
| Period | Week 1 starts Monday 7 December 2026. Week 13 ends Sunday 7 March 2027. |
| Repository | `ICMTeam/imce` (private until published) |
| Development | Autonomous agents (Claude Code implements, Codex or an independent Claude reviewer verifies) under [the development operating system](OS.md); the lead sets goals and watches [progress](STATUS.md) |

This file owns the goal, scope, decisions and gates. [OS.md](OS.md) owns how
the work is done. `research/` owns the nodes, covers and evidence: the work
breakdown is `research/contexts/`, and each gate's required content is its
cover in `research/covers/`. [STATUS.md](STATUS.md) is generated from them.

## 1. Goal

By 7 March 2027: **IMCE v1.0**, a first version of the intelligent
multiscale computing engine for problems with multiple temporal or spatial
scales. The scope is the full release baseline of the original one-year plan.
Nothing is reduced to a demonstration example. The engine is built layer by
layer: foundation, kernels, solvers, engine, then applications.

Given a mathematical problem, quantities of interest (QoIs), target
accuracy and a compute budget, IMCE identifies an admissible strategy with
low computational cost **within the searched set**, executes it, assesses its
result, and presents the computation and its evidence through reproducible
records, interactive visualisation and a constrained AI scientific assistant.
AI may also improve strategy prediction. **Mathematical admissibility and
realised error assessment remain authoritative.**

| Given | Returns |
|---|---|
| A mathematical problem: model, conditions, quantities of interest | A solution strategy: the chosen approximation, method, configuration and device |
| A target accuracy for each QoI | Computed results: the quantities of interest |
| A compute budget: time limit, hardware, cost | An error and cost assessment with its evidence class |

Research lines:

- **Temporal multiscale:** ODEs, stiffness, relaxation.
- **Spatial multiscale:** elliptic PDEs, oscillating coefficients,
  homogenisation.
- **Spatiotemporal multiscale:** joint space–time error and resolution.
- **Kinetic multiscale:** transport, collisions and asymptotic limits.

## 2. Decisions

| # | Topic | Decision |
|---|---|---|
| 1 | Licence | Apache-2.0 for everything in `imce`. |
| 2 | Language | C++20 for the four core targets. Python for references, research, training, tooling and, if ADR 0013 accepts it, the local application service. |
| 3 | Capacity | One lead and autonomous AI agents working continuously, up to three nodes in parallel. |
| 4 | References | The `asc-*` and `Mde*` repositories are read and copied from with attribution, never built against. |
| 5 | Hardware | CPU and CUDA. Device runs on the lead's RTX 3060 Laptop GPU (6 GB), recorded as `device` evidence. |
| 6 | Focus | Four families: ODE → elliptic → evolution → kinetic (ADR 0011). |
| 7 | Process | [OS.md](OS.md): contexts, restriction, covers, overlaps, claims, evidence, gluing. Replaces ADRs 0008, 0010 and 0015 and every earlier guide. |

## 3. Release scope

| Level | Content |
|---|---|
| **Release baseline (required)** | One assessed computation in each family: A relaxation ODE; B 1D heterogeneous diffusion; C 1D reaction–diffusion; D free transport and grey two-direction scattering with explicit, IMEX and AP compositions. Also: a rule-based engine; a posteriori error assessment without a reference solution; a CLI; a local web platform with a closed loop and replay; a constrained AI scientific assistant; CPU and CUDA paths. |
| **Research delivery (required, may be negative)** | An independent held-out evaluation of at least one learned strategy predictor |
| **Extensions (only with spare capacity)** | Learned predictor in production, frequency-dependent radiation, plasma, BGK, Python bindings, 2D |
| **Outside v1.0** | Kinetic–fluid coupling, 3D, multi-GPU, multi-tenant cloud, online learning |

The problems and references are defined in
[benchmarks.md](mathematics/benchmarks.md). Error evidence and cost follow
[error-and-cost.md](mathematics/error-and-cost.md). Learning follows
[learning-experiment.md](mathematics/learning-experiment.md). The
architecture (four layers, 27 modules, rules R1–R12) is in
[architecture/](architecture/README.md). Applications are in
[applications.md](architecture/applications.md).

### 3.1 Strategy selection

For problem $P$ choose an admissible strategy $s$ in the searched set that
minimises cost $C(P,s)$ under $E_j(P,s)\le\tau_j$ for every QoI and resource
usage within each budget.

- **Cost.** M1–M2 rank candidates on a deterministic work model with weights
  fixed in advance. From M3, where measured differences exceed the
  dispersion of repeated measurements, rank on measured time. Every cost of
  the request counts (R10).
- **Assessment.** Only evidence from the realised solve establishes that a
  target is met (R8). The normal path never reads a reference (R9).
- **No forced switch.** A gate requires an admissible, assessed choice and
  honest costs, not a change of method.

### 3.2 Contracts

Problem specification, method card and run record. Each version adds only
the fields a current consumer needs: v0 at M0 (ODE), v0.2 at M2 (spatial),
then the space–time and phase-space increments. ADR 0005 fixes versioning
and migration.

## 4. Gates

A gate passes only when `tools/imce-os cover <gate>` passes. That requires
every node of its cover to be glued with fresh claims and every required
overlap to agree. Each product checkpoint (PC) belongs to the gate after the
numerical work it presents.

| Gate | Date | Week | Content |
|---|---|---|---|
| M0 | 2026-12-20 | W2 | Development OS, build and architecture tests, execution model (ADR 0012), dependencies (ADR 0003), contracts v0 (ADR 0005), port map, A references, the whole foundation layer |
| M1 | 2027-01-10 | W5 | Intelligent ODE solve: FE, BE, Heun–Euler 2(1); global step-doubling estimate; work model; rule-based selection; run, assess, record, replay; CLI; CPU/CUDA conformance prototypes; M1 campaign |
| M2 | 2027-01-31 | W8 | Multiscale elliptic: conservative discretisation, homogenisation, spatial and model error, QoI-driven selection, contracts v0.2; PC1 (web loop and assistant); learning pre-registration (L1) |
| M3 | 2027-02-14 | W10 | Reaction–diffusion: semidiscrete and IMEX steppers, coupled error estimate, one device-resident path, `solvers.common`, joint (h, Δt) selection; PC2; learning evaluation (L2) |
| M4 | 2027-02-28 | W12 | Kinetic: phase-space transport, explicit/IMEX/AP compositions, grey scattering sweep with CPU/CUDA parity; PC3 |
| M5 | 2027-03-07 | W13 | PC4, held-out evaluation H1, audit H2, documentation and PC5 H3, release H4 |

**Never cut:** a posteriori error assessment, independent verification,
E1–E5 and R8–R11, the security rules and the gate campaigns. If the
forecast in [STATUS.md](STATUS.md) reads "AT RISK", the agents first
re-plan inside the scope by re-splitting nodes and widening parallelism.
A cut to the release baseline or a moved date is the lead's decision.

## 5. Risks

| Risk | Response |
|---|---|
| Estimates in node-days are wrong by a large factor | STATUS forecasts from the remaining critical path; re-plan at each gate |
| Stale claims cascade after a shared interface changes | Overlaps catch the incompatibility early; re-verification is scheduled first |
| Agents mark work done that is not | Gluing requires hashed evidence and a review by a different agent |
| A lead input (AI provider account, spending) arrives late | The assistant node runs on a deterministic test double; only the provider record is blocked |
| Device time competes with development on one laptop | Device evidence is batched per node and run outside long builds |
