# IMCE Plan

**IMCE v1.0, the intelligent multiscale computing engine, built layer by layer with the full capability scope.**

| | |
|---|---|
| Version | v3.0 (draft), 23 December 2026: one plan in layer order from M0, with the capability scope of section 3.3 |
| Period | Week 1 starts Monday 7 December 2026. The release gate (M8) is planned for 2027-07-11. |
| Repository | `ICMTeam/imce` (private until published) |
| Development | Autonomous agents (Claude Code implements, Codex or an independent Claude reviewer verifies) under [the development operating system](OS.md); the lead sets goals and watches [progress](STATUS.md) |

This file owns the goal, scope, decisions and gates. [OS.md](OS.md) owns how
the work is done. `research/` owns the nodes, covers and evidence: the work
breakdown is `research/contexts/`, and each gate's required content is its
cover in `research/covers/`. [STATUS.md](STATUS.md) is generated from them.

## 1. Goal

By 2027-07-11: **IMCE v1.0**, the intelligent multiscale computing
engine. It covers as much of scientific computing as one engine can state,
solve and assess: the capability scope of section 3.3 takes in the
capabilities of asc-cpp, MdeCpp and MdeMat and the standard methods none
of them has, in 1D to 3D, on CPU threads and one GPU. Nothing is reduced to a demonstration example. The engine is
built layer by layer, and each gate closes one layer or one part of it:
foundation (M0), kernels (M1 to M4), solvers (M5), engine (M6), then
applications (M7).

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
| 3 | Capacity | One lead and autonomous AI agents working continuously, three nodes in parallel. Scope comes before dates (lead, 23 December 2026): gate dates are forecasts, estimated again at every gate, and nothing is cut to meet one. |
| 4 | References | The `asc-*` and `Mde*` repositories are read, never built against. Each capability of theirs is rewritten or superseded by a listed IMCE capability (CTX-SCOPE-2), except differential-algebraic systems (lead, 23 December 2026: ODEs are enough). New work copies no reference code (lead, 23 December 2026); the files ported from asc-cpp before that date stay. |
| 5 | Hardware | CPU and CUDA. Device runs on the lead's RTX 3060 Laptop GPU (6 GB), recorded as `device` evidence. |
| 6 | Focus and order | The work follows the layers, not the problem families (lead, 23 December 2026): a node takes inputs only from its own or an earlier gate, and `tools/imce-os validate` refuses anything else. Within a layer the four multiscale families (ODE, elliptic, evolution, kinetic; ADR 0011) come first. |
| 7 | Process | [OS.md](OS.md): contexts, restriction, covers, overlaps, claims, evidence, gluing. Replaces ADRs 0008, 0010 and 0015 and every earlier guide. |

## 3. Release scope

| Level | Content |
|---|---|
| **Multiscale families (required)** | One assessed computation in each family: A relaxation ODE; B 1D heterogeneous diffusion; C 1D reaction–diffusion; D free transport and grey two-direction scattering with explicit, IMEX and AP compositions. Also: a rule-based engine; a posteriori error assessment without a reference solution; a CLI; a local web platform with a closed loop and replay; a constrained AI scientific assistant; CPU and CUDA paths. |
| **Research delivery (required, may be negative)** | An independent held-out evaluation of at least one learned strategy predictor |
| **Capability scope (required)** | Section 3.3. It includes what earlier versions listed as extensions or outside v1.0: learned predictors in production, frequency-dependent radiation, plasma, BGK, Python bindings, 2D and 3D. |
| **After v1.0** (lead, 23 December 2026) | MPI and several GPUs; Navier–Stokes, elasticity, Stokes and Helmholtz; integral and fractional equations; the Boltzmann collision operator; Vlasov–Maxwell; kinetic–fluid coupling; AI-enhanced numerics (surrogates, learned closures and preconditioners) |
| **Outside v1.0** | Differential-algebraic systems, multi-tenant cloud, online learning |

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

### 3.3 Capability scope

Every capability has two tiers. **Library**: the kernel or solver is
callable, with order or convergence tests against independent references
(M0 to M5). **Engine**: it also has a method card, can be selected, and
its result is assessed a posteriori (M6). `docs/capabilities.yaml`
(CTX-SCOPE-2) is the machine-readable list, and a test keeps it equal to
the code.

| Gate | Layer | Capabilities |
|---|---|---|
| M0 | Foundation | Development OS, build and architecture tests, contracts v0, references A to E. Types and status; memory spaces and the execution model (ADR 0012), then execution model 2 (reducers, 1D to 3D ranges, contexts, OpenMP, deterministic device sums); arrays and views with float and complex scalars, read-only views, slices and padding; BLAS 1 to 3 with cuBLAS; tridiagonal, banded and cyclic solves; dense factorisations, least squares, SVD and eigenvalues with optional LAPACK and cuSOLVER; sparse formats and Sparse BLAS with cuSPARSE; random engines, distributions and low-discrepancy sequences; FFT; JSON, configuration and command line; array, mesh, VTK, HDF5 and checkpoint files; metering and profiling; records; installation, components, sanitizers |
| M1 | Kernels I | 1D meshes and quadrature; geometry; tensor grids in 1D to 3D with every boundary type; simplicial and unstructured meshes with import; adaptive refinement; the full quadrature set; observation; Newton, CG and tridiagonal algebra, then the operator interface, Krylov solvers, preconditioners, geometric and algebraic multigrid, direct solves with automatic choice, fixed point, Newton and Newton–Krylov, large eigenproblems, domain decomposition; optimisation |
| M2 | Kernels II | 1D conservative elliptic operator and effective coefficient; modal and nodal bases, projection and filters; interpolation, norms and diagnostics in any dimension; finite differences; finite volumes with reconstruction, limiters and Riemann fluxes; finite elements (Lagrange, discontinuous, nonconforming, H2, H(div), H(curl)); DG; semi-Lagrangian transfer; spectral methods; phase space in 1D and in any dimension |
| M3 | Kernels III | Forward and backward Euler, Heun–Euler 2(1) and the semidiscrete IMEX stepper, then tableau-driven explicit and implicit Runge–Kutta with step control, dense output and events; BDF and Adams; additive Runge–Kutta and IMEX multistep; splitting, exponential and Rosenbrock methods; structure-preserving integrators; multirate, averaging, projective and parallel-in-time methods; SDEs; explicit, IMEX and AP compositions; device-resident kernels |
| M4 | Kernels IV | Step-doubling, spatial, algebraic, model and space–time estimates, then a posteriori estimation for every discretisation (residual, recovery, equilibrated, goal-oriented; truncation and sampling terms); h, p, hp and space–time adaptivity; homogenisation in any dimension; MsFEM, GMsFEM, LOD and HMM; asymptotic-preserving and micro–macro machinery; dynamical low rank; model reduction; uncertainty quantification; operator calculus, adjoints and sensitivities |
| M5 | Solvers | Families A to D (relaxation ODE, heterogeneous diffusion, reaction–diffusion, transport and grey scattering) and `solvers.common`; general ODE systems; SDEs; general elliptic problems; nonlinear, fourth-order, curl-curl and eigenvalue problems; parabolic problems; hyperbolic problems and conservation laws; radiation and neutral-particle transport; BGK-type gas models; plasma (Vlasov–Poisson, Fokker–Planck); low-rank kinetic solvers; multiscale strategies in every family; inverse problems, control and data assimilation |
| M6 | Engine | Request, catalogue, assessment, run, record and replay; the public Solve entry and the solver-family adapter; rule-based, QoI-driven, joint and kinetic selection; contracts v0.2 and 1.0 with migration; a mathematical problem language; method cards for two or three strategies of every problem class, every other method usable by name and assessed alike; selection over discretisation, solver, time method, resolution and device; restartable, adaptive, concurrent runs; learned predictors in production |
| M7 | Applications | CLI; web platform with closed loop and replay (PC1 to PC4); constrained AI assistant; learning pre-registration and evaluation (L1 to L3); Python package; study tools; CLI, web and assistant over every capability |
| M8 | Release | Held-out evaluation H1, audit H2, documentation and PC5 H3, theory manual and gallery H5, release H4 |

The rules hold for every capability: mathematical admissibility and
realised error assessment remain authoritative (R8 to R11), only
foundation calls vendor libraries (ADR 0012), and expected values in
tests come from references, never from the code under test.

A capability that generalises existing code (for example tensor grids in
1D to 3D for the 1D mesh) is built in its own directory behind the same
interface, and the node that builds it shows that it agrees with the
existing code. The callers of the existing code are moved onto the
generalisation once per layer, in one change before that layer's gate,
keeping every recorded assertion; the existing code stays, as a wrapper
where it has one (section 3.4).

### 3.4 Moving existing code onto a generalisation

Lead decision, 28 December 2026. This section replaces the timing in the
last paragraph of section 3.3. A node that builds a capability
generalising existing code builds it in its own directory and shows that
it agrees with the existing code, by an exact conversion or a comparison
test on the existing code's inputs. The existing code is moved onto the
generalisation once per layer, in one change before that layer's gate,
with the recorded results unchanged. The paragraph in section 3.3 was
reworded in the first such change, the M1 layer end (1 January 2027),
which also follows the decision of 31 December 2026 (the user agreed to
the lead's proposal "搬迁只切换调用方"): a migration switches the callers
only; the existing code is kept, as a wrapper over the generalisation
where it has one, and removing it is a later decision.

Callers not migrated at the M1 layer end, with what is owed:
- the time-stepping caller of SolveNewton() (kernels/time step.h): the
  time-stepping caller is not migrated; SolveNonlinearNewton() has no
  caller-provided workspace entry; owed: such an entry, then the
  migration, at the layer end of the time-stepping owner (M3);
- the IMEX stage solve of kernels/time/semidiscrete (imex.h
  SolveIterative()): SolveKrylov() allocates its work vectors on every
  call and has no caller-provided workspace entry, while a stage solve
  works in the preallocated stage vectors; owed: such an entry, then the
  migration, at the layer end of its owner (M3);
- kernels/multiscale effective.h keeps UniformMesh: CTX-K-HOMOG replaces
  the 1D effective coefficient at M4.
- solvers/elliptic periodic_diffusion.h keeps UniformMesh: its tests
  compare the solver bit for bit with the scheme of kernels.space on a
  UniformMesh and count reference decisions that a last-bit change of a
  cell centre can move; owed: the switch with those tests restated, at
  the layer end of its owner (M5).

## 4. Gates

A gate passes only when `tools/imce-os cover <gate>` passes. That requires
every node of its cover to be glued with fresh claims and every required
overlap to agree. The product checkpoints (PC) belong to the applications gate M7.

| Gate | Date | Week | Content |
|---|---|---|---|
| M0 | 2027-01-17 | | Foundation layer, contracts, references and trusted workflow (section 3.3) |
| M1 | 2027-02-14 | | Kernels I: meshes, quadrature, algebra and optimisation (section 3.3) |
| M2 | 2027-03-14 | | Kernels II: bases and spatial discretisations in 1D to 3D (section 3.3) |
| M3 | 2027-03-28 | | Kernels III: time integration and device-resident kernels (section 3.3) |
| M4 | 2027-04-25 | | Kernels IV: estimation, adaptivity, multiscale, reduction and uncertainty (section 3.3) |
| M5 | 2027-05-23 | | Solver layer (section 3.3) |
| M6 | 2027-06-13 | | Engine layer (section 3.3) |
| M7 | 2027-07-04 | | Applications and learning (section 3.3) |
| M8 | 2027-07-11 | | Held-out evaluation, audit, documentation and the v1.0 release (section 3.3) |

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
