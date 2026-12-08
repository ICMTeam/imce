# IMCE Plan

**One year to IMCE v1.0, the intelligent multiscale computing engine.**

| | |
|---|---|
| Version | v1.0 baseline, 4 December 2026 (S0.2) |
| Period | Week 1 starts Monday 7 December 2026. Week 52 ends Sunday 5 December 2027. |
| Repository | `ICMTeam/imce` (private until published) |
| Developer | One person, full-time, working with Codex and Claude |

## 0. How to use this file

This file is the single shared plan. Codex and Claude read it at the start of every session, before any other work.

The lead authorised the present correction. All role and workflow
changes of S0.2 items 16–19, including section 8 and the section 9.1
role table and their use in guides, instructions and units, require
ADR 0015 to be effective on trusted main. While it is Proposed, ADRs 0008 and 0010 and the lead's explicit
mandates govern. PR #4 leaves ADR 0015 Proposed. Its separate adoption
PR follows the lead's planning authorisation, independent review and
merge under ADR 0010. The isolation launcher stays inactive pending its
own T10/T11 evidence and security authorisation.
The prohibition on running candidate code on the GPU host already follows
from ADR 0010.

- The root instruction files (`AGENTS.md` for Codex, `CLAUDE.md` for Claude) stay short and point here.
- Section 2 (decisions), section 5 (layer rules) and section 9 (working model) are binding. Do not work around them. A technical exception goes through a decision record (ADR 0015); an exception on a matter the lead owns waits for the lead.
- This file owns goals, scope, principles and gates. Other documents each own one thing:

  | Document | Sole responsibility |
  |---|---|
  | `docs/PLAN.md` | Goals, scope, principles, gates and package status |
  | [`docs/architecture/`](architecture/README.md) | Module boundaries, real dependencies, interface responsibilities, application boundaries |
  | [`docs/roadmap/`](roadmap/README.md) | Phased build order, first consumers, capacity, critical path, cut order |
  | `docs/mathematics/` | Models, algorithms, references, error definitions, the learning-experiment protocol |
  | `docs/tasks/` | Unit specifications, dependencies, acceptance, status and module ownership |
  | `docs/decisions/` | Decisions, rationale and partial supersession |
  | `docs/evidence/`, `docs/gates/` | Actual results, tests and gate decisions |

- Section 8 holds the work packages. Every piece of work belongs to exactly one package ID (for example `F3` or `W1`). Name the ID in branch names, commit messages and pull requests.
- Technical decisions are delegated to Claude and Codex under [ADR 0015](decisions/0015-delegated-technical-decisions.md): Claude proposes with evidence, Codex reviews independently, the decision is recorded and takes effect with the merge. The lead owns goals, scope, gate dates, resources, external commitments, accounts and security authorisations, device runs and merging. Assistants change this file only in a reviewed pull request; the `Status` columns and the progress log in section 13 only with evidence.
- Unit-day figures are estimates, not commitments. They are re-estimated at M0 from measured throughput.

ADRs 0009 (vertical integration), 0010 (trusted workflow) and 0011
(multiscale roadmap) are accepted or designated for adoption on merge as recorded in their
ADRs. ADR 0015 proposes the delegated procedure and execution boundary. This plan
describes one roadmap. ADRs 0012 (execution), 0013 (web) and 0014 (AI)
are Proposed; the units that depend on them name them under
`needs_decisions` and cannot start until they are accepted under ADR
0015. Rules that these records would change stay as written here until
then.

## 1. Goal

By 5 December 2027: **IMCE v1.0**, a first version of the intelligent multiscale computing engine for problems with multiple temporal or spatial scales.

Given a mathematical problem, quantities of interest (QoIs), target
accuracy and a compute budget, IMCE identifies an admissible strategy
with low computational cost **within the searched set**, executes it,
assesses its result, and presents the computation and its evidence
through reproducible records, interactive visualisation and a
constrained AI scientific assistant. AI may also improve strategy
prediction and supply validated numerical candidates, but
**mathematical admissibility and realised error assessment remain
authoritative**. The aim is explainable strategy selection, not a
global optimum over an unbounded strategy space.

| Given | Returns |
|---|---|
| A mathematical problem: model, conditions, quantities of interest | A solution strategy: the chosen mathematical approximation, numerical method, configuration and device |
| A target accuracy for each QoI | Computed results: the quantities of interest |
| A compute budget: time limit, hardware, cost | An error and cost assessment with its evidence class: what the answer cost and how far to trust it |

Engine selection keeps the requested mathematical problem and its targets fixed.

Research lines: temporal multiscale (ODEs, stiffness, fast–slow
dynamics, high-frequency oscillation); spatial multiscale (elliptic
PDEs, oscillating coefficients, homogenisation, high contrast, local
scales); spatiotemporal multiscale (evolution PDEs, joint space–time
error and resolution); kinetic multiscale (phase space, transport,
collisions and asymptotic limits, reusing the first three).

Principles: one architecture baseline; mathematics before applications;
independent error assessment; consumer-driven implementation; numerical
correctness before performance; rules before learning; evidence before
claims; minimal implementation before expansion.

## 2. Decisions (binding, made 4 December 2026)

| # | Topic | Decision |
|---|---|---|
| 1 | Licence | Apache-2.0 for everything in `imce`. All MdeCpp authors have agreed to Apache-2.0. |
| 2 | Language | C++ first (C++20). Python for research, reference data, model training, bindings and repository tooling (ADR 0002). Python for the local application service is proposed in ADR 0013. Python never enters the four core targets. `asc-xde` and `asc-no` do not feed IMCE. |
| 3 | Capacity | One developer, full-time for the year, assisted by Codex and Claude. |
| 4 | Home | All new work lives in the GitHub organisation `ICMTeam`. `imce` is the engine's repository and, for now, the only one. |
| 5 | References | The `asc-*` and `Mde*` repositories stay where they are. They are references, **not dependencies**. Code is carried over by copying with attribution. |
| 6 | Hardware | Both CPU and GPU are supported. The GPU path is CUDA. GPU tests run by hand on the lead's computer (NVIDIA GeForce RTX 3060 Laptop GPU, 6 GB) on reviewed, explicitly authorised revisions (section 9.4). |
| 7 | Visibility | Every repository is private during development and becomes public once it is published. |
| 8 | Focus | Multiscale computation in four families, ODE → elliptic → evolution → kinetic (ADR 0011, superseding ADR 0001 decision 8 in part). Kinetic simulation is the fourth family and the long-term application domain. BGK remains the gas application. |
| 9 | Later | Reducing BGK to Euler or Navier–Stokes in the regions where that is valid is future work, outside v1.0. |

To revisit:

- **At gate M1 (7 March 2027):** whether build policy, developer tools or the C++ foundation should become their own `ICMTeam` repositories. Reasons to split are staged publication, a second consumer, or an interface that has been stable for a full release.
- **Before publishing (package H2):** check licence notices for carried-over code, confirm the history holds no secrets.

## 3. Release scope

| Level | Content |
|---|---|
| **Release baseline (required)** | One assessed computation in each family: A relaxation ODE, B 1D heterogeneous diffusion, C 1D reaction–diffusion, D free transport and grey two-direction scattering; a rule-based engine; a posteriori error assessment that needs no reference solution; CLI; a minimal closed loop and replay in a local web simulation platform; a constrained AI scientific assistant |
| **Research delivery (required, reported honestly, may be negative)** | An independent held-out evaluation of at least one learned strategy predictor |
| **Extensions (need capacity and approval)** | A learned predictor in the production policy; frequency-dependent radiation, plasma, BGK; Python bindings; 2D; small experiments with AI-enhanced numerics |
| **Outside v1.0** | Kinetic–fluid coupling, 3D, multi-GPU and clusters, multi-tenant cloud service, online learning, general symbolic modelling, new physical domains |

| Family | Baseline problem | Research extensions (map only) |
|---|---|---|
| A · Temporal | Scalar relaxation with an initial layer; forward Euler, backward Euler, Heun–Euler 2(1) | Fast–slow, nonlinear relaxation, multirate, highly oscillatory; higher-order RK, BDF, IMEX, exponential, splitting, AP and UA integration |
| B · Spatial | Periodic 1D coefficient; fine and homogenised strategies; QoI-driven selection | Non-periodic media, contrast, layers; FV, FE, DG, MsFEM, HMM, LOD, adaptivity, domain decomposition |
| C · Spatiotemporal | 1D manufactured reaction–diffusion with independent spatial and temporal scales | Splitting, adaptive space–time control |
| D · Kinetic | Periodic free transport and grey two-direction scattering with explicit, IMEX and AP compositions | Frequency-dependent radiation, VP, VPFP, 1D/2D BGK |

[The benchmark specification](mathematics/benchmarks.md) defines the
problems and references. The [technology map](architecture/technology-map.md)
is not binding.

## 4. Architecture

[The architecture](architecture/README.md) owns the four layers, the 27
release-baseline logical modules, their dependency graph, ownership
rules and the binding rules R1–R12. [Applications](architecture/applications.md)
(CLI, web platform, AI assistant, training tools) sit outside the four
core targets. This section states what the engine optimises and what it
may claim.

### 4.1 Strategy selection

For problem $P$ choose an admissible strategy $s$ in the searched set
that minimises cost $C(P,s)$ under $E_j(P,s)\le\tau_j$ for every QoI and
resource usage within each budget. A candidate names an approved model
approximation, method, parameters, algebraic solver and device. Keep
the requested physical model fixed when comparing approximations.

- **Cost objective.** M1–M2 rank candidates on a deterministic work
  model with non-negative weights fixed in advance, and measure wall
  time and memory alongside. From M3 rank on measured or calibrated time
  where candidates differ by more than the dispersion of repeated
  measurements. Every cost of the request counts (R10), including the
  error estimator.
- **Assessment.** Only evidence from the realised solve establishes that
  a target is met (R8). The normal path never looks up a reference (R9).
  The evidence classes, outcomes and rules E1–E5 are in
  [error-and-cost.md](mathematics/error-and-cost.md).
- **No forced switch.** A gate requires an admissible, assessed choice
  and honest costs, not a change of method.
- If evidence is missing, permit a budgeted trial or report
  `assessment_unavailable`. Report infeasibility relative to the searched
  set and the stated constraints.

### 4.2 Contracts

Problem specification, method card and run record stay the three
contracts. Implement only the fields a current consumer needs; versions
0.x increase at each gate; long-term names are reserved in
`docs/contracts.md`; C++ types are generated only for consumed fields.
ADR 0005 (S5.1) fixes versioning, compatibility and migration.

| Contract | M1 minimum | Later increments |
|---|---|---|
| Problem specification | Version, problem and model IDs, ODE parameters and declared scales, time interval, initial value, QoI observation rules, metrics and tolerances, budget and device | M2 spatial domain, boundaries, coefficients, model approximation; M3 coupled scale paths; M4 phase-space domain; on demand: file data, statistical confidence |
| Method card | ID and version, family, order, stability predicate, parameters, device, work model, error estimator and its applicability predicate, evidence status | Multiscale paths, composition compatibility, model error, verified AP/UA properties |
| Run record | Inputs and digests, candidates and rejection reasons, strategy and attempts, results, error evidence, work and measured resources, verdict, minimal replay source | Space–time and model error, GPU information, field-data references, calibration fields; from M3 the predictor ID, version and fallback reason |

### 4.3 Execution

Proposed in [ADR 0012](decisions/0012-hybrid-execution.md): fixed
foundation primitives and portable parallel execution exported by
foundation, with vendor APIs and device resources only in foundation,
a required CPU-only build, explicit transfers and synchronisation, and
device parity only for declared device paths. Until it is accepted the
rule in section 5.2 and the parity rule of section 10 hold, and no unit
that touches device execution starts. The one exception is S0.3, which
gathers the compile evidence in a stand-alone project under
`foundation/prototypes/adr0012/`. Only its L1 code uses vendor APIs or
launches. The authorised worker runs the CPU build and only compiles
the CUDA build. S0.3 keeps logs in `docs/decisions/0012-evidence/`.
The lead authorises the worker before start and controls any device run
at the reviewed head SHA.

## 5. Repository

### 5.1 Layout of `ICMTeam/imce`

```text
imce/
  foundation/    L1: core, runtime, array, linalg, io, metering, records
  kernels/       L2: algorithm kernels
  solvers/       L3: ODE, elliptic, evolution and kinetic problem families
  engine/        L4: specification to assessment
  apps/          CLI, local web service and pages (outside the four targets)
  python/        research, bindings and training tools
  benchmarks/    verification suite and reference data
  tests/
  cmake/         build policy, adopted from asc-cmake
  docs/          plan, architecture, roadmap, decisions, tasks, evidence
```

A directory is created by the first approved unit that needs it (R5).

### 5.2 Layer rules (binding)

- Each layer is a separate build target with its own folder.
- A layer may include and link only the layers below it. Tests forbid upward dependencies.
- `foundation/` is the only place that may contain CUDA-specific or vendor-specific code. ADR 0012 (Proposed) would replace this rule; the replacement takes effect only when ADR 0012 is accepted.
- Applications and tools may link the core targets; the core targets never depend on them.
- No build dependency on any `asc-*` or `Mde*` repository.
- Everything in the repository is Apache-2.0. Carried-over code keeps its attribution and is listed in a notices file.
- The repository is private until published.

### 5.3 Why one repository

The interfaces between layers will change every week this year. With one developer, each split adds version pinning, release steps and a separate CI. One repository means a change that crosses layers lands in one commit and one CI run, and Codex and Claude see the whole tree with one instruction file. Because the layers are separate targets with enforced direction, a later split is mechanical.

## 6. References

These repositories are read, compared against and copied from. They are not moved and are not dependencies.

| Repository | Version read on 4 Dec 2026 | Licence | What it is | Role in this plan |
|---|---|---|---|---|
| [escapetiger/MdeMat](https://github.com/escapetiger/MdeMat) | 1.0.0 | MIT | MATLAB toolbox: finite difference, finite element, spectral, DG and SLDG, ODE and DAE time integration, splitting, low-rank, with plasma and radiation applications | Source of independent reference results where the corresponding method or model exists. Stays in MATLAB. |
| [escapetiger/MdeCpp](https://github.com/escapetiger/MdeCpp) | last change July 2026 | Apache-2.0 by agreement of its authors (file to be updated in S1) | First C++ port: arrays with CPU and GPU memory, algebra, mesh, geometry, finite elements, quadrature, time integrators, kinetic states, six 1D mini-apps | Reference for the numerics to carry over |
| [AI4SciComp/asc-cpp](https://github.com/AI4SciComp/asc-cpp) | 1.0.0 | Apache-2.0 | C++20 foundation: core, utilities, expression, dense, sparse, random. BLAS routines are serial reference implementations. CUDA components are experimental. | Reference for the L1 arrays |
| [AI4SciComp/asc-cmake](https://github.com/AI4SciComp/asc-cmake) | 0.1.0 | Apache-2.0 | Reusable CMake build policy | Build policy to adopt into `cmake/` |
| [AI4SciComp/asc-py](https://github.com/AI4SciComp/asc-py) | 0.1.0 | Apache-2.0 | Array bridge across NumPy, PyTorch and JAX | Reference for the training side |
| [AI4SciComp/asc-os](https://github.com/AI4SciComp/asc-os) | 0.1.0 | Apache-2.0 | Research records and agent contexts | Reference for the workflow |
| [AI4SciComp/asc-devtools](https://github.com/AI4SciComp/asc-devtools) | 1.0.0 | Apache-2.0 | Command-line tool for work across repositories | Not needed while there is one repository |

asc-cpp and MdeCpp overlap in arrays, devices and expressions. The port map (package S6) picks one source for each module and marks every module as port, rewrite or drop.

## 7. Timetable

Week 1 starts Monday 7 December 2026. Each gate requires reviewed
evidence and is decided on mathematical and engine conditions only:
independent algorithm verification, executable strategy selection,
reliable error evidence, whole-request cost, failure handling and
reproducibility. A date remains a target if a prerequisite slips.

| Gate | Weeks | Date | Mathematical delivery |
|---|---|---|---|
| M0 | W1–4 | 2027-01-03 | Minimal skeleton, the execution model decided, M1 contracts and references, a trusted development and test workflow |
| M1 | W5–13 | 2027-03-07 | Intelligent ODE solve: FE, BE, Heun–Euler 2(1); a posteriori error assessment; work model; CLI and event seam; both CPU/CUDA conformance prototypes |
| M2 | W14–26 | 2027-06-06 | Multiscale 1D elliptic: fine direct solve, homogenisation, QoI-driven selection, spatial and model error assessment |
| M3 | W27–39 | 2027-09-05 | Manufactured 1D reaction–diffusion: independent and joint refinement, space–time optimisation, one device-resident path |
| M4 | W40–48 | 2027-11-07 | Free transport and grey two-direction scattering: explicit, IMEX and AP compositions; validation across scales; CPU/GPU agreement on released paths |
| M5 | W49–52 | 2027-12-05 | Independent held-out tests, cost and reliability, replay, full demonstration, release |

Product checkpoints follow the gates by three weeks (PC4 by two), because
a family's interface is built only after its solve loop runs and the last
week before a gate is a hardening week. A late checkpoint does not reopen
a gate.

| Checkpoint | Date | Content |
|---|---|---|
| PC1 | 2027-03-28 (end of W16) | Minimal web loop and assistant prototype |
| PC2 | 2027-06-27 (end of W29) | Elliptic views, assistant extension, learning step L1 |
| PC3 | 2027-09-26 (end of W42) | Space–time views and playback, assistant extension, L2 report |
| PC4 | 2027-11-21 (end of W50) | Kinetic views and GPU preview, assistant extension |
| PC5 | 2027-12-05 (with M5) | Integrated web, AI and engine demonstration and documentation |

[Applications](architecture/applications.md) gives each checkpoint's
minimum acceptance.

## 8. Work packages

Two tracks: **N**, numerical computation and engine (the critical path,
decides the gates), and **P**, web products and AI (consumes only public
entries and job directories, never blocks N, yields first when capacity
is short). [The roadmap](roadmap/README.md) gives windows, unit
estimates, the critical path and the cut order. The
[task index](tasks/README.md) tracks specified units. At the preceding
gate Claude specifies one- to three-day units with paths, dependencies
and independent oracles, Codex reviews them, and the lead merges the
planning pull request. No unit starts on a proposal alone.

### Phase 0 · Setup and contracts (W1–4)

| ID | Package | Acceptance | Status |
|---|---|---|---|
| S0 | Architecture and roadmap | ADR 0011 accepted; S0.2 baseline merged; ADR 0012 evidence (S0.3) | In progress |
| S1 | Toolchain, providers, licences | ADRs 0002, 0003 and 0004 | In progress |
| S2 | Repository and policy | Licence, rules and policy tests | In progress |
| S3 | CPU/CUDA skeleton | Green layer tests, CPU CI, CUDA build path and a manual GPU run on a reviewed SHA | Not started |
| S4 | Unit workflow | Records of S0.1, S1.1, S4.2; unified in-flight rule; seven-step skills (S4.1); baseline-side scope check (S4.3, P1) | In progress |
| S5 | M1 contracts | ADR 0005; problem specification, method card and run record v0.1 with M1 fields only | Not started |
| S6 | Reference port map | Sources, licences and port decisions for M1 consumers (ADR 0006) | Not started |
| S7 | Benchmark references | Catalogue v0; exact references for A, B (cross-check), D1, D2 frozen | Not started |

### Phase 1 · Temporal multiscale computing (W5–13, PC1 W12–16)

| ID | Track | Delivery | Status |
|---|---|---|---|
| F3 | N | Execution contract; both conformance prototypes on CPU and RTX 3060 | Not started |
| F1 | N | Owning arrays and views | Not started |
| F4 | N | Read validated problem input | Not started |
| F5 | N | Write run records | Not started |
| I1 | N | FE, BE with scalar Newton, Heun–Euler 2(1); `solvers/ode`; step doubling and local control; cards, rule selection, work model; CLI, event seam and job directory | Not started |
| F7 | N | Hardening and gate M1 report | Not started |
| W1 | P | Local service, page, CLI/web consistency tests | Not started |
| A1 | P | Provider-neutral adapter, test double, drafts and record explanations, failure paths | Not started |

[Phase 1 units](tasks/PHASE1_OUTLINE.md)

### Phases 2–5 · Expansion through consumers

| ID | Track | Window | Delivery | Status |
|---|---|---|---|---|
| F2 | N | W14–16 | Provider tridiagonal and linear solves for the first consumer | Not started |
| K1 | N | W14–17 | Conservative 1D flux operator with design order and flux balance | Not started |
| K3 | N | W16–17 | Assembly and algebraic residual control | Not started |
| B1 | N | W18–22 | Fine and homogenised elliptic solves, common observations, model-error evidence | Not started |
| K7 | N | W23–25, W32–36, W46 | Error assessment for B1, then C1 and the kinetic sweep | Not started |
| E1 | N | W23–25 | Validate spatial families, coefficients and declared scales | Not started |
| E2 | N | W23–25 | QoI-driven spatial selection | Not started |
| K2 | N | W27–30 | Reuse I1 steppers on a semidiscrete state | Not started |
| C1 | N | W29–32 | Reaction–diffusion composition with separate spatial and temporal orders; one device-resident path | Not started |
| E4 | N | W32–35 | Joint step/mesh ranking along separate and coupled scale paths | Not started |
| E5 | N | W35–36 | Execute, monitor and retry within the remaining budget | Not started |
| X1 | N | W37–38 | Replay A–C, extract `solvers.common` where two models agree | Not started |
| K4 | N | W40–42 | Upwind and Lax–Wendroff transport, CPU and CUDA | Not started |
| K5 | N | W43–46 | Explicit, IMEX and diffusion-AP scattering compositions | Not started |
| R1 | N | W42–47 | Grey scattering model, exact moment, the K7 sweep | Not started |
| E7 | N | W47 | CLI replay and frozen policy comparisons | Not started |
| H1 | N | W49 | Independent target, cost, failure and reproduction tests on held-out groups | Not started |
| H2 | N | W50 | Clean installation, robustness, provenance and licence audit | Not started |
| H3 | N | W51 | Reproducible examples, method cards, benchmark report | Not started |
| H4 | N | W52 | Lead review, publication approval, v1.0 tag | Not started |
| W2 | P | W27–29 | Elliptic views (PC2) | Not started |
| A2 | P | W27–29 | Assistant for elliptic problems and sweep proposals (PC2) | Not started |
| L1 | P | W20–29 | Pre-registration, data export, grouping, rule-baseline evaluation | Not started |
| W3 | P | W40–42 | Space–time views, playback, binary field frames (PC3) | Not started |
| A3 | P | W40–42 | Assistant for space–time tasks (PC3) | Not started |
| L2 | P | W30–42 | Training, one held-out evaluation, independent report | Not started |
| W4 | P | W48–50 | Kinetic views and GPU preview (PC4) | Not started |
| A4 | P | W48–50 | Assistant for kinetic tasks (PC4) | Not started |
| W5 | P | W51–52 | Demonstration, documentation, export and replay (PC5) | Not started |
| A5 | P | W51–52 | Integrated assistant acceptance (PC5) | Not started |

Extensions keep their IDs and start, by priority, only with spare capacity that does not put a release-baseline gate at risk (ADR 0015); adding one not listed here is the lead's: L3
(learned predictor in production), R2 (frequency-dependent radiation),
V1/V2 (VP/VPFP), U1/U2 (1D/2D BGK), K6 (subdomain coupling), further
sparse/FFT providers, F4 checkpointing, F6 inference runtime, S4.4
recovery automation, MdeMat export harness (S7.2) and kinetic exports
(S7.3).

## 9. Working model

| Primary role | Responsibilities |
|---|---|
| Project lead · Strategy and authorisations | Goals, product objectives, scope, gate dates, resources and spending, external commitments, accounts and security authorisations, device runs, merge |
| Claude Code · Primary developer | Technical decision proposals, unit specifications and scheduling, implementation, tests, documentation, unit execution and evidence recording |
| Codex · Primary reviewer and refiner | Independent review, verification of technical decisions, mathematical verification, targeted corrections, refinement, performance and reliability review |

### 9.1 Life of a work unit

| Step | Owner | Deliverable |
|---|---|---|
| 1 · Specify | Claude, reviewed by Codex | Write the unit's mathematics, scope and acceptance tests in a planning pull request; Codex reviews them; the lead merges it. |
| 2 · Implement | Claude | Implement the unit and run its tests. |
| 3 · Review | Codex | Independently check Claude's committed implementation and report findings on that SHA. |
| 4 · Refine | Codex | Make targeted, in-scope corrections. Return substantial redesign to Claude, or settle it by evidence under ADR 0015. |
| 5 · Verify | CI and independent reviewer | Test the revised implementation. Claude independently reviews substantive Codex changes on the final head. |
| 6 · Merge | Lead | Require independent ACCEPT, passing required CI for the exact base/head, trusted base-side scope verification, actual merge authority and required approvals (ADR 0010). |
| 7 · Record | Claude | Link the evidence to the reviewed head and merged revision, then update status. |

Only the lead may explicitly exchange assistant roles for an exceptional
unit, including an architecture revision or specialist investigation.
Record the assignment in the unit. Neither assistant approves its own
substantive change. The agent guide defines the evidence needed when
the head changes.

### 9.2 Rules

- **Specification before code.** No package starts without written acceptance tests.
- **Independent checks.** Tests come from exact solutions, independent quadrature and pinned reference exports, never from the implementation.
- **Two units in flight at most.** A unit is in flight from its start until its valid Record is merged into `main`, including failed or paused work. Delete a unit branch after its merge. The lead's review is the bottleneck.
- **Small packages.** A unit of work is sized at one to three days, so that a review stays readable.
- **No hidden context.** Each session starts from files in the repository: the instruction file, this plan, the unit file and the decision records. Nothing may depend on a chat history.
- **No unattended autopilot** until S4.1 has brought the autopilot and unit-record skills to the seven steps of 9.1 and the lead has accepted a watched run.
- **Trusted execution.** Run candidate code only in trusted hosted CI or a separately authorised disposable worker. Host dispatchers and all helpers must be from an independently approved baseline (ADR 0015 B).
- **Decisions by evidence.** A material technical decision is proposed with its evidence, reviewed independently and recorded (ADR 0015). Disagreements are settled by proof, experiment, prototype or acceptance criterion; neither assistant counts its own substantive change as reviewed.
- **Fixed workspaces, branches per unit.** Claude and Codex share one development workspace and use it one after the other; units are branches, not folders. A temporary working tree is only for parallel work or recovery. Check the workspace before every switch (AGENT_GUIDE section 13).
- **Saved, revision-bound reviews.** Every review is a saved report that names its base and head SHAs, kept outside the repository and posted on the pull request. A re-review checks the previous findings and the corrections, and renews the whole review only when the architecture or the base changed (AGENT_GUIDE section 7).

### 9.3 Rules for assistants

Do:

- State the unit ID you are working on before you start.
- Read the unit file and its acceptance tests first. If either is missing, ask for it. Do not invent it.
- Keep changes inside the paths the unit lists.
- Run the tests on CPU, and report what needs the GPU host.
- Report what was done, what evidence shows it, and what is not done.

Do not:

- Change a decision in section 2, a layer rule in section 5.2, or a contract schema without an accepted decision record (ADR 0015); a section 2 decision the lead owns changes only by the lead.
- Run code that has not been reviewed and merged on the GPU host, including a candidate launcher, dispatcher or scope checker.
- Add a dependency on an `asc-*` or `Mde*` repository. Copy with attribution, as the port map says.
- Add a third-party dependency that is not in `docs/dependencies.json`.
- Weaken, skip or delete a test to make a change pass.
- Derive expected values from the code under test.
- Mark a unit `Done` without the evidence named in its unit file.
- Put CUDA-specific code outside `foundation/` (section 5.2).

### 9.4 GPU verification

The lead runs GPU tests by hand on a reviewed and explicitly authorised
SHA with a script (S3.4), and records a clean tree, toolchain, device,
command, output and SHA. The evidence goes with the PR and is reviewed
independently. No self-hosted runner that any workflow could schedule
is registered until a trusted admission mechanism exists. On
4 December 2026 the GitHub API returned 403 for branch protection and
rulesets on this private repository and `main` was unprotected; the
reliable control is the lead's merge with an exact-SHA check.

### 9.5 Decision records

A decision record is a short file in `docs/decisions/` with a number, a date, the problem, alternatives, evidence, decision, rationale, independent review, risks and verification status, and consequences. One is needed for any change to the decisions, the scope, the layer rules, the contract schemas, the third-party dependencies or the port map. Technical records follow ADR 0015; records on matters the lead owns wait for the lead.

## 10. Verification

- **Reference results:** exact solutions, independent flux quadrature, manufactured sources and pinned exports, kept in `benchmarks/` and independent of production C++. Benchmark drivers read them; the engine never does (R9).
- **Order tests:** every discretisation and time integrator shows its design order of convergence in CI.
- **Estimator tests:** effectivity per regime, false successes and false failures on cases disjoint from calibration (E3, E4).
- **Limit tests:** every asymptotic-preserving composition recovers the correct limit at fixed discretisation, with independent intermediate-scale checks.
- **CPU and GPU parity:** every kernel and solver passes the same tests on both. ADR 0012 (Proposed) would limit this to paths a method card declares device-capable, with a per-gate scope; that takes effect only when ADR 0012 is accepted.
- **Architecture tests:** CI fails on an upward dependency between layers; each layer has a consumer test that links only its public target (R6).
- **Schema tests:** problem specifications, method cards and run records validate against their schemas.
- **Long CUDA runs** are scheduled overnight, because the one GPU machine is also the development computer.

At M4 and H1 freeze the candidate set, hardware, precision, seeds, trial
caps and accounting rules. Run manual, rule and eligible learned
policies on identical requests with the same budgets. Use independent
reference runs to enumerate the tested feasible set. Report, by domain,
regime and device, target and budget satisfaction, feasible selection,
cost relative to the best tested feasible option, prediction-interval
coverage, false successes and false failures, selection and trial
overhead and replay agreement. Keep all failed runs. Split by problem
group before training or tuning. Ship learning only on a frozen
independent test under the thresholds of
[the learning protocol](mathematics/learning-experiment.md).

## 11. Progress control

Claude writes each gate report and decision proposal from the evidence,
Codex verifies it, and the decision is recorded here with the merge
(ADR 0015). M0.1 supplies the first gate report.

| Gate | Phase | Required evidence | Status |
|---|---|---|---|
| M0 | P0 | Execution model decided, M1 contracts and references, CPU skeleton and CI, CUDA build path, recorded units | Not started |
| M1 | P1 | Assessed temporal choice with a posteriori evidence, work model, CLI and event seam, CPU/CUDA prototypes | Not started |
| M2 | P2 | Finite-scale spatial evidence, model-error evidence and QoI-driven choice | Not started |
| M3 | P3 | Joint mesh/step comparison, cross-family replay, one device-resident path | Not started |
| M4 | P4 | Free transport, scattering compositions and CPU/GPU parity (section 10) | Not started |
| M5 | P5 | Independent evaluation and lead publication | Not started |

[The roadmap](roadmap/README.md) holds the capacity table, critical path
and cut order. Review estimates at each phase midpoint and at every
gate. A missed mathematical or parity gate remains open; a cut to a
release-baseline capability needs the lead's approval and is never
made by redefining a gate. Never cut: a posteriori error assessment,
independent verification, E1–E5, R8–R11, security constraints and the
hardening week before each gate.

## 12. Risks and safeguards

| # | Risk | Safeguard |
|---|---|---|
| 1 | Scope outgrows one person | Two tracks; P yields first; the cut order in the roadmap |
| 2 | Plausible but wrong code | Tests written from references first, a second assistant as checker, order and estimator tests in CI |
| 3 | Engine meets the layers too late | One assessed solve at M1 through all four layers |
| 4 | Foundation keeps changing | Algorithms live in their own modules (ADR 0012); execution and view lifetimes fixed before storage APIs |
| 5 | Too little data to learn from | Rules are the baseline; the learned predictor ships only above a pre-set threshold |
| 6 | GPU doubles the test surface | If ADR 0012 is accepted, parity only for declared device paths; a CPU-only build in CI |
| 7 | Lead merge capacity | Technical decisions delegated (ADR 0015); the lead applies all step 6 controls; measure weekly; P track yields |
| 8 | AP at a limit masks errors at intermediate scales | Independent kinetic comparisons along each claimed scale path |
| 9 | Trials and estimators consume the budget | Charge every cost before dispatch; the estimator's cost enters selection |
| 10 | Unchecked Git steps authorise excess changes | Lead merge with exact-SHA check; baseline-side scope check (S4.3) |
| 11 | An endpoint or mean hides a bad layer or gradient | Separate QoIs for layer, local gradient, endpoint and mean |
| 12 | Error sources interact in a coupled PDE | Verify both refinement directions, then the coupled path |
| 13 | A local estimate is read as a global error | E2, E5; embedded differences only for step control |
| 14 | The assistant invents numbers or acts on injected text | Read-only tools, no submission tool, numbers rendered from records (ADR 0014) |

Risk 1 is the one most likely to occur. The response is always the same: protect the gates and the definition of done, and give up breadth from the extension list.

## 13. Progress log

Add one line each Friday, newest first.

| Date | Week | Packages touched | Evidence | Notes |
|---|---|---|---|---|
| | | | | |

## 14. Glossary

| Term | Meaning |
|---|---|
| ICM | Intelligent computational mathematics, the project |
| IMCE | Intelligent multiscale computing engine, the product of this plan |
| Asymptotic-preserving (AP) | At fixed discretisation on a stated scale path, the scheme remains stable under a scale-independent restriction and reduces to a consistent limit discretisation |
| BGK | The Bhatnagar–Gross–Krook relaxation model of the Boltzmann equation |
| DG, SLDG | Discontinuous Galerkin; semi-Lagrangian discontinuous Galerkin |
| Effectivity index | Estimated error divided by true error |
| Evidence class | Prediction, indicator, posterior estimate, certified bound or reference error |
| IMEX | Implicit–explicit time integration |
| Method card | Machine-readable description of what a composition can do and where it is valid |
| Product checkpoint (PC) | A dated checkpoint of the P track, three weeks after its gate |
| Run record | Machine-readable record of one solve: what was asked, what was chosen, error and cost |
| Work model | Deterministic cost from raw operation counts with weights fixed in advance |
| Gate | A dated checkpoint (M0 to M5) that is passed only on evidence |
| Reference | An earlier repository that is read and copied from but is not a dependency |
