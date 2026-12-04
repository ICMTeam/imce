# IMCE Plan

**One year to IMCE v1.0, the intelligent multiscale computing engine.**

| | |
|---|---|
| Version | v0.7, 4 December 2026 |
| Period | Week 1 starts Monday 7 December 2026. Week 52 ends Sunday 5 December 2027. |
| Repository | `ICMTeam/imce` (private until published) |
| Developer | One person, full-time, working with Codex and Claude |
| Intended location of this file | `imce/docs/PLAN.md` |

## 0. How to use this file

This file is the single shared plan. Codex and Claude read it at the start of every session, before any other work.

- The root instruction files (`AGENTS.md` for Codex, `CLAUDE.md` for Claude) should stay short and point here.
- Section 2 (decisions) and section 5 (layer rules) are binding. Do not work around them. If a task seems to need an exception, stop and ask the lead.
- Section 8 holds the work packages. Every piece of work belongs to exactly one package ID (for example `F3` or `K5`). Name the ID in branch names, commit messages and pull requests.
- Section 9 says how a package is carried out and when it counts as done.
- Only the lead changes decisions, scope, dates and gates. Assistants may update the `Status` columns and the progress log in section 13, and only with evidence.
- Items marked **Proposed** are starting points to be fixed by the package named next to them.

The lead approved the roadmap and four layers in ADR 0009 and the
workflow policy in ADR 0010. Its automated controls await implementation
and verification in S4.3 and S4.4.
The S5 field tables await separate mathematical review under ADR 0005.

## 1. Goal

By 5 December 2027: **IMCE v1.0**, a first version of the intelligent multiscale computing engine for kinetic simulation of radiation, plasma and fluids.

The engine's contract:

| Given | Returns |
|---|---|
| A mathematical problem: model, conditions, quantities of interest | A solution strategy: the chosen kinetic scheme, configuration and device |
| A target accuracy: tolerated error and required confidence | Computed results: the quantities of interest |
| A compute budget: time limit, hardware, cost | An error and cost assessment: what the answer cost and how far to trust it |

Every layer, work package and gate is justified by how it helps the engine honour this contract.

## 2. Decisions (binding, made 4 December 2026)

| # | Topic | Decision |
|---|---|---|
| 1 | Licence | Apache-2.0 for everything in `imce`. All MdeCpp authors have agreed to Apache-2.0. |
| 2 | Language | C++ first (C++20). Python for model training, bindings and repository tooling (accepted extension in ADR 0002). `asc-xde` and `asc-no` do not feed IMCE. |
| 3 | Capacity | One developer, full-time for the year, assisted by Codex and Claude. |
| 4 | Home | All new work lives in the GitHub organisation `ICMTeam`. `imce` is the engine's repository and, for now, the only one. |
| 5 | References | The `asc-*` and `Mde*` repositories stay where they are. They are references, **not dependencies**. Code is carried over by copying with attribution. |
| 6 | Hardware | Both CPU and GPU are supported. The GPU path is CUDA. GPU tests run on the lead's computer (NVIDIA GeForce RTX 3060). |
| 7 | Visibility | Every repository is private during development and becomes public once it is published. |
| 8 | Focus | Kinetic simulation. Fluid dynamics is treated through the BGK equation. |
| 9 | Later | Reducing BGK to Euler or Navier–Stokes in the regions where that is valid is future work, outside v1.0. |

To revisit:

- **At gate M1 (7 March 2027):** whether build policy, developer tools or the C++ foundation should become their own `ICMTeam` repositories. Reasons to split are staged publication, a second consumer, or an interface that has been stable for a full release.
- **Before publishing (package H2):** check licence notices for carried-over code, confirm the history holds no secrets, and restrict the test runner on the lead's computer to trusted branches.

## 3. Scope of IMCE v1.0

Radiation, plasma and fluid problems share one structure: a kinetic equation
with model-specific scales (optical thickness, collisionality, Knudsen number).
Version 1.0 stays kinetic and chooses how to resolve those scales.

**In version 1.0**

| Aspect | Scope |
|---|---|
| Domains | Radiative transfer, plasma kinetics, gas dynamics through the BGK equation |
| Scale treatment | Kinetic models throughout, with asymptotic-preserving schemes across regimes |
| Dimensions | 1D and 2D in space, plus velocity or angle |
| Hardware | CPU and GPU (CUDA) from one code path, on a single node |
| Selection | Rules first, then learned error and cost predictors |
| Access | Command line, Python, and a tool interface for AI agents |

**Later, not in version 1.0**

- Reduction to Euler or Navier–Stokes by region (kinetic–fluid coupling)
- Chemical and biological systems
- 3D and unstructured meshes
- Clusters and multi-GPU runs
- Neural surrogates that replace solvers
- Industry-specific products

Notes:

- Limits are still tested. An asymptotic-preserving scheme must recover the diffusion, high-collisionality or Euler limit as the scale parameter vanishes.
- Within v1.0 the engine chooses among kinetic schemes, discretisations, resolutions and hardware.
- Correct results on both CPU and GPU are required. GPU performance tuning beyond the hot loops is a stretch item.
- Problem sizes are chosen to fit one consumer GPU (RTX 3060).

## 4. Architecture

Build one assessed solve across the four layers, then expand around
working consumers. Each target depends only on layers below it.

### 4.1 Foundation interface (L1)

These names describe responsibilities within one target. S6 maps asc-cpp
arrays and other reference code to consumers. S1.2 selects providers.

| Area | IMCE owns | Delegate or defer |
|---|---|---|
| core | Status, indices, explicit scalar type and units | Standard library facilities |
| containers + execution | Owning buffers, borrowed strided views, extent, layout, memory and execution spaces, explicit copy and completion | Allocation, scheduling and device calls through L1 |
| linalg | Shape, layout, accessibility, workspace, failure and completion contracts | BLAS, LAPACK, sparse direct solves and FFT through accepted providers |
| io | Configuration reading and artifact provenance | HDF5 and other formats at the first consumer |
| contracts | Validated versioned data and serialization shared by the four layers | Interpretation by L3/L4 |
| inference | Load a versioned predictor and evaluate features in C++ | Accepted runtime if the P4 experiment proceeds |

Before publishing array or linalg interfaces, F3 and F1 agree ranks,
strides, lifetime through completion, legal host/device access and how
errors surface at synchronisation. Test a host view, a device transfer
and a reduction. L2 receives provider-neutral operations. K3 owns PDE
residuals, preconditioners and stopping rules.

### 4.2 Numerical composition (L2 and L3)

Organise kernels around $\partial_t f + T(f)=C_{\varepsilon}(f)+S(f)$.
Each family defines its physical state, scales, closure and measure.
Grey transfer supplies scattering and angular moments. Vlasov–Poisson
supplies a density moment, field solve and force term. BGK supplies its
moment-dependent relaxation. L3 supplies initial and boundary data,
composes the scheme and defines observables and their error assessment.

L2 supplies DG/FD spaces, projection, traces and fluxes, characteristic
tracing and remapping for SLDG, quadrature and moments. Steppers compose
explicit transport, implicit collision solves or split evolution maps.
An AP claim attaches to the complete composition and a specified limit
path. K5 checks the limiting discrete equation and tests intermediate
regimes. K6 handles subdomains of one kinetic model. K7 supplies error
indicators for refinement and measures work. L4 decides whether another
attempt fits the remaining budget.

Fix the data contracts, sign convention, operator inputs/outputs, view
lifetimes and execution semantics at first use. Prototype typed
callables for the first two strategies. Extract shared concepts only
after consumers demonstrate compatible state, stage and boundary
semantics. A future low-rank state or exponential stepper can supply its
own operations. Both are outside the v1.0 commitments.

### 4.3 Strategy optimisation (L4)

For a fixed physical problem $P$, minimise predicted end-to-end wall time
over admissible strategies $s$, subject to each QoI error target and each
resource limit. Time is cumulative. Host and device memory limits apply
to peaks. A strategy includes the composed method, spatial and velocity
or angular discretisation, resolution, degree, integrator, step, solver
parameters and device. Report the finite set actually tested.

| Responsibility | Input and decision | Output |
|---|---|---|
| Problem analyzer | Validate physical data, units and scale definitions | Normalised features, QoI targets or input failure |
| Method registry | Resolve versioned cards, evidence and assumptions | Applicable model and operator capabilities |
| Strategy generator | Enumerate allowed configurations and compositions | Candidates or rejection codes for incompatible stages, CFL, device or memory |
| Error predictor | Rule or calibrated estimate for each target | Prediction, uncertainty and validity range |
| Cost predictor | Work, backend, calibration and peak storage | Time and memory predictions with provenance |
| Strategy optimizer | Filter candidates on all targets and remaining resources | Cheapest predicted feasible configuration with deterministic strategy-ID tie-break |
| Execution manager | Dispatch, time selection, trials, transfers and solves | Results, incurred costs and remaining budget |
| Adaptive controller | Compare observed error and cost with targets | Stop or try an untried admissible configuration within the remaining budget and retry cap |
| Result assessment | Check evidence for every QoI and all limits | Outcome, evidence class, uncertainty, costs and replay record |
| Learning feedback | Group records by input family, regime and hardware | Offline calibration and disjoint validation datasets |

Compare the conservative end of the prediction interval at the requested
confidence with each tolerance. A justified deterministic upper estimate
may also screen candidates within its declared assumptions. Where a
validated assessment is missing, mark feasibility unknown.

These are responsibilities, initially ordinary functions and data within
the engine. If evidence is missing, permit a budgeted trial or report
assessment unavailable. Report infeasibility relative to the searched
set and stated constraints. Only evidence from the realised solve can
establish target satisfaction. A prediction alone cannot qualify.

### 4.4 Data contracts

S5.1–S5.3 specify the proposed v0.1.0 schemas and invalid fixtures.
L1 stores the contracts. L3 describes the physical inputs and produces
QoI evidence. L4 interprets the evidence and writes the decision history.

| Contract | Consumer | Question answered |
|---|---|---|
| Problem specification | Analyzer and solver | Which physical inputs and derived scales define the problem, and what must each QoI achieve under the shared budget? |
| Method card | Registry and generator | Which composition, parameter ranges, scale paths, properties and evidence make a strategy admissible? |
| Run record | Assessor and offline evaluation | What was tried, selected, rejected, spent and measured, and can another run reproduce it? |

Each has a versioned schema and CI examples. A kernel or solver ships
with its card and a run record from a consuming solve. Schema changes
require a decision record. ADR 0005 will fix field-level choices.

For example, consider an illustrative grey slab with absorption depth
0.1 and derived scattering depth 10. Request relative density error
0.01 and absolute outgoing flux error 0.002, a CPU device and ten
seconds. Join the two scale names to a card's declared ranges. Reject a
CUDA-only strategy. For a compatible CPU composition, retain predictions
for both targets and the configured mesh, step and angular grid. If
selection and a trial take three seconds, only seven seconds remain.
A final solve may pass density and miss flux. Record the miss even if
the predictor estimated both would pass. A missing flux assessment also
precludes success. These numbers illustrate the contract, not run data.

For the release benchmark the objective is measured total time. Its
pre-run surrogate ranks the candidates. An error prediction can screen
or prioritise a trial but cannot certify its result.

## 5. Repository

### 5.1 Layout of `ICMTeam/imce`

```text
imce/
  foundation/    L1: containers, execution, provider interfaces, IO and
  contracts
  kernels/       L2: algorithm kernels
  solvers/       L3: radiation, plasma, fluid
  engine/        L4: specification to assessment
  python/        bindings and model training
  benchmarks/    verification suite and reference data
  tests/
  cmake/         build policy, adopted from asc-cmake
  docs/          this plan, decision records, agent guide
```

### 5.2 Layer rules (binding)

- Each layer is a separate build target with its own folder.
- A layer may include and link only the layers below it. Tests forbid upward dependencies.
- `foundation/` is the only place that may contain CUDA-specific or vendor-specific code.
- No build dependency on any `asc-*` or `Mde*` repository.
- Everything in the repository is Apache-2.0. Carried-over code keeps its attribution and is listed in a notices file.
- The repository is private until published.

### 5.3 Why one repository

The interfaces between layers will change every week this year. With one developer, each split adds version pinning, release steps and a separate CI. One repository means a change that crosses layers lands in one commit and one CI run, and Codex and Claude see the whole tree with one instruction file. Because the layers are separate targets with enforced direction, a later split is mechanical.

## 6. References

These repositories are read, compared against and copied from. They are not moved and are not dependencies.

| Repository | Version read on 4 Dec 2026 | Licence | What it is | Role in this plan |
|---|---|---|---|---|
| [escapetiger/MdeMat](https://github.com/escapetiger/MdeMat) | 1.0.0 | MIT | MATLAB toolbox: finite difference, finite element, spectral, DG and SLDG, ODE and DAE time integration, splitting, low-rank, with plasma and radiation applications | Source of reference results for every C++ kernel and solver. Stays in MATLAB. |
| [escapetiger/MdeCpp](https://github.com/escapetiger/MdeCpp) | last change July 2026 | Apache-2.0 by agreement of its authors (file to be updated in S1) | First C++ port: arrays with CPU and GPU memory, algebra, mesh, geometry, finite elements, quadrature, time integrators, kinetic states, six 1D mini-apps | Reference for the numerics to carry over |
| [AI4SciComp/asc-cpp](https://github.com/AI4SciComp/asc-cpp) | 1.0.0 | Apache-2.0 | C++20 foundation: core, utilities, expression, dense, sparse, random. BLAS routines are serial reference implementations. CUDA components are experimental. | Reference for the L1 arrays |
| [AI4SciComp/asc-cmake](https://github.com/AI4SciComp/asc-cmake) | 0.1.0 | Apache-2.0 | Reusable CMake build policy | Build policy to adopt into `cmake/` |
| [AI4SciComp/asc-py](https://github.com/AI4SciComp/asc-py) | 0.1.0 | Apache-2.0 | Array bridge across NumPy, PyTorch and JAX | Reference for the training side |
| [AI4SciComp/asc-os](https://github.com/AI4SciComp/asc-os) | 0.1.0 | Apache-2.0 | Research records and agent contexts | Reference for the workflow |
| [AI4SciComp/asc-devtools](https://github.com/AI4SciComp/asc-devtools) | 1.0.0 | Apache-2.0 | Command-line tool for work across repositories | Not needed while there is one repository |

asc-cpp and MdeCpp overlap in arrays, devices and expressions. The port map (package S6) picks one source for each module and marks every module as port, rewrite or drop.

## 7. Timetable

Week *n* starts on Monday 7 December 2026 plus 7 × (*n* − 1) days. Phases 1 to 4 each end with a hardening week.

| Phase | Weeks | Dates | Gate | Release at exit |
|---|---|---|---|---|
| P0 · Setup and contracts | W1–W4 | 7 Dec 2026 – 3 Jan 2027 | M0 | Skeleton and contracts |
| P1 · Minimum viable engine | W5–W13 | 4 Jan – 7 Mar 2027 | M1 | Transport engine v0.1 |
| P2 · Cross-scale kernels | W14–W26 | 8 Mar – 6 Jun 2027 | M2 | kernels v0.2 |
| P3 · Specialised solvers | W27–W39 | 7 Jun – 5 Sep 2027 | M3 | solvers v0.3 |
| P4 · Engine expansion | W40–W48 | 6 Sep – 7 Nov 2027 | M4 | IMCE v0.9 |
| P5 · Harden and release | W49–W52 | 8 Nov – 5 Dec 2027 | M5 | IMCE v1.0 |

M0 fixes the data contracts and test oracles. M1 demonstrates a CPU solve
and the execution contract on CPU/CUDA. M2 extends the slice to CUDA
and multiscale operators. M3 adds domains. M4 compares strategies.
H1 tests frozen policies on held-out inputs.

## 8. Work packages

Status values: `Not started`, `In progress`, `Done`, `Cut`. A package is `Done` only when its "Done when" condition is shown by evidence.

### Phase 0: Setup and contracts (W1–W4, 7 Dec – 3 Jan)

| ID | Work package | Weeks | Done when | Status |
|---|---|---|---|---|
| S0 | Review architecture, contracts and roadmap | W1 | Lead reviews ADRs 0009–0010 and the linked unit specifications | In progress |
| S1 | Close decisions, pick libraries, relicense MdeCpp | W1 | Decision records merged | In progress |
| S2 | ICMTeam: create imce with its licence and rules | W1 | Private repository, Apache-2.0 | In progress |
| S3 | Skeleton, CPU and GPU CI, dependency tests | W1–W2 | Empty layers build and test on both | Not started |
| S4 | Agent workflow: instructions, package template | W1–W6 | First package recorded, trusted spec and recovery tests pass | In progress |
| S5 | Contracts v0: problem spec, method card, run record | W2–W4 | Schemas versioned and validated | Not started |
| S6 | Port map from asc-cpp, MdeCpp and MdeMat | W3 | Each module: port, rewrite or drop | Not started |
| S7 | Benchmark list v0 for radiation, plasma and fluid | W3–W4 | Reference data exported from MdeMat | Not started |

**Exit M0, 3 January 2027:** the IMCE repository is live in ICMTeam, the skeleton is green on CPU and GPU, and the contracts, port map and benchmark list are fixed.

Notes:

- S3 registers the lead's computer (RTX 3060) as the machine that runs the CUDA
  tests. Schedule trusted commits only. The lead controls which revisions reach
  the self-hosted runner.
- S4.1 reviews early runs at M0. S4.3–S4.4 deliver the approved enforcement and
  recovery changes during P1.

### Phase 1: Minimum viable engine (W5–W13, 4 Jan – 7 Mar)

| ID | Work package | Weeks | Done when | Status |
|---|---|---|---|---|
| F3 | Execution contract, host and CUDA smoke tests | W5–W6 | Actual L2 difference operator, transfers, strided view and reduction pass on CPU/CUDA before F1 APIs freeze | Not started |
| F1 | Core, arrays/views and first dense provider calls | W7–W8 | Ownership, shape and provider parity tested | Not started |
| F4 | Read the problem and referenced data | W8 | Round-trip the slice input with provenance | Not started |
| F5 | Emit validated run records | W9 | CPU run and failure records load in Python | Not started |
| I1 | Two transport strategies, rule selection and assessment | W9–W12 | M1 oracle and failure cases in the Phase 1 outline pass | Not started |
| F7 | Hardening and gate evidence | W13 | CPU solve, CUDA conformance, reproducibility and cost report | Not started |

**Exit M1, 7 March 2027:** reproduce a periodic transport QoI from a
validated request with two distinct methods, a time budget and an
independent reference. Record the selected configuration, achieved error,
total cost and outcome. Keep GPU CI green throughout. The
[Phase 1 outline](tasks/PHASE1_OUTLINE.md) gives the dependency order,
workload and oracle. S4.3–S4.4 share the W5–W6 allocation.

### Phase 2: Cross-scale kernels (W14–W26, 8 Mar – 6 Jun)

| ID | Work package | Weeks | Done when | Status |
|---|---|---|---|---|
| F2 | Sparse storage and provider solves after F1/F3 | W14–W16 | Reference systems and parity before K3 | Not started |
| K1 | Grids, phase space, DG and FD spaces, quadrature | W14–W16 | Design order on test functions | Not started |
| K2 | Time stepping: explicit, implicit, IMEX, splitting | W16–W18 | Design order on stiff tests | Not started |
| K3 | Linear and nonlinear solves with preconditioners | W18–W19 | Iteration counts within bounds | Not started |
| K4 | Kinetic transport: DG and semi-Lagrangian schemes | W19–W21 | Matches MdeMat references | Not started |
| K5 | Asymptotic-preserving: IMEX and micro–macro | W21–W23 | Correct discrete limit and intermediate-scale errors on declared paths | Not started |
| K6 | Domain decomposition across subdomains | W23–W24 | Coupled run matches single run | Not started |
| K7 | Error and cost hooks, method cards, hardening | W25–W26 | kernels v0.2 tagged | Not started |

**Exit M2, 6 June 2027:** demonstrate scale-dependent strategy selection
on the scattering benchmark specified in S7.1. K5 supplies the three
distinct candidate schemes. K7 owns a driver in `benchmarks/` outside
the four layer targets. It calls the I1 engine and measures the candidates. Repeat M1 selection and assessment
on CPU and CUDA. Every delivered kernel passes order, parity and applicable
structure/limit tests. Add dense factorisation, FFT, sparse GPU adapters
and F4 checkpoint/restart with a consuming kernel or solver. F4 restart
must reproduce its QoIs. Schedule each adapter before that consumer.

Notes:

- Kernels are carried over from MdeCpp where they exist and written against MdeMat references where they do not.
- K6 couples subdomains of the same kinetic model. Coupling a kinetic region to a fluid region is future work.
- K7 gives every kernel a method card and the hooks that report error and cost.

### Phase 3: Specialised solvers (W27–W39, 7 Jun – 5 Sep)

| ID | Work package | Weeks | Done when | Status |
|---|---|---|---|---|
| R1 | Radiation: grey radiative transfer, thin to thick | W27–W28 | Diffusion limit recovered when thick | Not started |
| R2 | Radiation: frequency-dependent transfer with matter | W29–W30 | Standard wave tests reproduced | Not started |
| V1 | Plasma: Vlasov–Poisson | W31–W32 | Landau damping and two-stream | Not started |
| V2 | Plasma: Vlasov–Poisson–Fokker–Planck | W33–W34 | Correct limit at high collisionality | Not started |
| U1 | Fluid: BGK equation in 1D across Knudsen numbers | W35–W36 | Shock tube matches references | Not started |
| U2 | Fluid: BGK equation in 2D with wall boundaries | W37–W38 | Euler limit recovered when dense | Not started |
| X1 | Common solver interface, method cards, hardening | W39 | solvers v0.3 tagged | Not started |

R1, V1 and U1 compose the K1–K5 operators with physical data and
model-specific diagnostics. R2, V2 and U2 extend their own first solver
and remain the domain stretch items. X1 freezes only the common
capabilities demonstrated in all three domains. Add F4 field output
and structured input when the first benchmark consumes them.

**Exit M3, 5 September 2027:** each domain offers at least two kinetic scheme options, with a method card and accuracy and cost measured on CPU and GPU.

Notes:

- All three solvers are kinetic. Limits appear here only as tests.
- Each domain gets at least two scheme options (for example different transport or time-stepping kernels), so the engine has a real choice to make.
- If the phase runs late, the second package of a domain is the stretch item, not the hardening week.

### Phase 4: Engine expansion (W40–W48, 6 Sep – 7 Nov)

| ID | Work package | Weeks | Done when | Status |
|---|---|---|---|---|
| F6 | Optional inference adapter and Python round trip after F5/E3 | W44–W46 | Reproduce trained predictions on CPU/CUDA before E6 evaluation | Not started |
| E1 | Problem specification, validation, regime detection | W40 | Rejects ill-posed specs with reasons | Not started |
| E2 | Method library: registry of method cards | W41 | Lists valid options per problem | Not started |
| E3 | Error and cost predictors calibrated on run records | W42–W43 | Prediction error is measured | Not started |
| E4 | Selector under accuracy and budget constraints | W43–W44 | Reports cost relative to the cheapest tested feasible strategy | Not started |
| E5 | Executor, monitoring, assessment and fallback | W45 | Recovers when a target is missed | Not started |
| E6 | Learned predictors served through L1 inference | W46 | Beats the rule baseline, or is dropped | Not started |
| E7 | Command line, Python and agent interfaces; hardening | W47–W48 | IMCE v0.9 tagged | Not started |

**Exit M4, 7 November 2027:** on the benchmark suite, IMCE meets the accuracy
target within budget, and its choices are compared with the cheapest tested
feasible strategy.

Notes:

- E1/E2 generalise the I1 analyzer and cards. E3 consumes F5 records
  through a grouped dataset export. E4/E5 generalise the bounded I1
  rule and fallback. Keep the original rule as a measured baseline.
- E6 trains on eligible training groups from the run records collected since
  Phase 1.
- Because both CPU and GPU are supported, the hardware choice in E4 is a real decision with measured costs on each.
- E7 includes a tool interface so that Claude and Codex can call the engine directly.

### Phase 5: Harden and release (W49–W52, 8 Nov – 5 Dec)

| ID | Work package | Weeks | Done when | Status |
|---|---|---|---|---|
| H1 | Evaluation on held-out cases | W49 | Report compares each choice with the best | Not started |
| H2 | Robustness: failures, reproducibility, clean install | W50 | Installs and runs on a fresh machine | Not started |
| H3 | User guide, method cards, benchmark report | W51 | The tutorial runs as written | Not started |
| H4 | Publish: repository public, report, registration | W52 | IMCE v1.0 tagged and public | Not started |

**Exit M5, 5 December 2027:** IMCE v1.0 is published. The repository becomes public, with its benchmark report.

Definition of done for v1.0. If any one fails, the release is not ready:

- **Coverage:** radiation, plasma and fluid problems run from one specification format.
- **Choice:** the engine selects among at least two options per domain and reports why.
- **Trust:** every result carries per-QoI evidence or an explicit unavailable
  assessment, total cost and a reproducible record. Success requires all targets
  and budgets to be met.

No features are added in this phase. Held-out cases are problems inside the three domains that were not used to tune the rules or train the predictors.

## 9. Working model

| Primary role | Responsibilities |
|---|---|
| Project lead · Architect and final approver | Product strategy, mathematical formulations, algorithm specifications, architecture, acceptance criteria and final approval |
| Claude Code · Primary developer | Most implementation, modules, tests, documentation, unit execution and evidence recording |
| Codex · Primary reviewer and refiner | Architecture and code review, mathematical verification, defect detection, targeted corrections, refinement and performance optimisation |

### 9.1 Life of a work unit

| Step | Owner | Deliverable |
|---|---|---|
| 1 · Specify | Lead | Approve the unit's mathematics, scope and acceptance tests. |
| 2 · Implement | Claude | Implement the unit and run its tests. |
| 3 · Review | Codex | Independently check Claude's committed implementation and report findings on that SHA. |
| 4 · Refine | Codex | Make targeted, in-scope corrections. Return substantial redesign to Claude or seek a lead decision. |
| 5 · Verify | CI and independent reviewer | Test the revised implementation. Claude independently reviews substantive Codex changes on the final head. |
| 6 · Approve and merge | Lead | Check that the reviews and CI cover the exact revision, then merge or return. |
| 7 · Record | Claude | Link the evidence to the reviewed head and merged revision, then update status. |

Only the lead may explicitly exchange assistant roles for an exceptional
unit, including an architecture revision or specialist investigation.
Record the assignment in the unit. Authors cannot independently verify
their own substantive work. The agent guide defines the evidence needed
when the head changes.

### 9.2 Rules

- **Specification before code.** No package starts without written acceptance tests.
- **Independent checks.** Tests come from MdeMat references and exact solutions, never from the implementation.
- **Two threads at most.** The lead's review is the bottleneck, so limit the work in flight.
- **Small packages.** A unit of work is sized at one to three days, so that a review stays readable. Split a work package into such units when needed.
- **No hidden context.** Each session starts from files in the repository: the instruction file, this plan, the package description and the decision records. Nothing may depend on a chat history.

### 9.3 Rules for assistants

Do:

- State the package ID you are working on before you start.
- Read the package description and its acceptance tests first. If either is missing, ask for it. Do not invent it.
- Keep changes inside the layer the package belongs to, unless the package says otherwise.
- Run the tests on CPU, and on GPU where the package touches execution, before reporting.
- Report what was done, what evidence shows it, and what is not done.

Do not:

- Change a decision in section 2, a layer rule in section 5.2, or a contract schema without a decision record approved by the lead.
- Add a dependency on an `asc-*` or `Mde*` repository. Copy with attribution, as the port map says.
- Add a third-party dependency that is not on the list chosen in S1.
- Weaken, skip or delete a test to make a change pass.
- Derive expected values from the code under test.
- Mark a package `Done` without the evidence named in its "Done when" column.
- Put CUDA-specific code outside `foundation/`.

### 9.4 Decision records

A decision record is a short file in `docs/decisions/` with a number, a date, the context, the decision and its consequences. One is needed for any change to the decisions, the scope, the layer rules, the contract schemas, the third-party dependencies or the port map.

## 10. Verification

- **Reference results:** MdeMat provides the reference data. It is exported into `benchmarks/` and never regenerated from the C++ code.
- **Order tests:** every discretisation and time integrator shows its design order of convergence in CI.
- **Limit tests:** every asymptotic-preserving kernel and solver recovers the correct limit as the scale parameter vanishes.
- **CPU and GPU parity:** every kernel and solver passes the same tests on both.
- **Architecture tests:** CI fails on an upward dependency between layers.
- **Schema tests:** problem specifications, method cards and run records are validated against their schemas.
- **Long CUDA runs** are scheduled overnight, because the one GPU machine is also the development computer.

For manufactured solutions, derive the source and analytic QoIs
independently. Check observed order under refinement with other errors
controlled. Sweep scales separately and along coupled paths. Compare
kinetic reference errors at intermediate points and discrete limit errors
at fixed mesh. Check conservation residuals, stability restrictions,
positivity where claimed, reproducible replay and CPU/GPU timings with
correctness checks. S7.1 binds claims to cases, norms and tolerances.

At M4 and H1 freeze the candidate set, hardware, precision, seeds, trial
caps and accounting rules. Run manual, rule and eligible learned policies
on identical requests with the same budgets. Use independent reference
runs to enumerate the tested feasible set. Report counts and denominators
by domain/regime/device for target satisfaction, budget satisfaction,
and feasible selection among requests with a tested feasible option.
Report cost divided by the best tested feasible cost on successful pairs,
failures separately, prediction interval coverage and width, runtime and
peak memory prediction errors, false success and false failure counts,
selection/trial overhead and replay agreement. Keep all failed runs.
Split by problem group before training or tuning, including refinements
and retries of one case in the same split. Ship learning only on a frozen
independent test with lower paired total cost and no regression in
target/budget satisfaction or false success under lead-set thresholds.

## 11. Progress control

Six gates. A phase is finished when its evidence exists, not when its weeks are used up.

| Gate | Date | Release | Evidence at the gate | Status |
|---|---|---|---|---|
| M0 | 3 Jan 2027 | Skeleton and contracts | CI green on CPU and GPU; schemas fixed | Not started |
| M1 | 7 Mar 2027 | Transport engine v0.1 | Two CPU strategies, exact QoI, full cost, replay and CPU/CUDA conformance | Not started |
| M2 | 6 Jun 2027 | kernels v0.2 | Order, limit and intermediate errors on CPU/CUDA; measured strategy changes on scattering sweep | Not started |
| M3 | 5 Sep 2027 | solvers v0.3 | Three-domain report on CPU and GPU | Not started |
| M4 | 7 Nov 2027 | IMCE v0.9 | Targets met on the benchmark suite | Not started |
| M5 | 5 Dec 2027 | IMCE v1.0 | Held-out evaluation; repository public | Not started |

Capacity after M1 is a planning envelope, revisited at each gate. In
P2 allocate at most 43 of 65 weekdays to provider, kernel and parity
implementation, leaving 17 for review/rework and five for hardening.
Within those 43 days reserve 7 for F2, 3 for F1 dense/FFT adapters,
3 for F3 parity and device adapters and 3 for F4 restart. The other 27
cover kernel work including expansion of the existing I1 transport.
K1/K2 and the consumed F2 operations precede K3/K4 compositions, then
K5 regime tests and K7 evidence. In P3 reserve ten days per primary
domain (R1, V1, U1), up to five per stretch package, 15 for review and
five for hardening. In P4 cap E1–E5 implementation at 22 days, F6/E6 at
six for a single already-supported runtime and E7 interfaces at five,
leaving seven for review and five for
hardening. Re-estimate from throughput before assigning unit files.
If F6/E6 cannot fit six days with independent evaluation, drop that
experiment. Allocate stretch work only when baseline evidence is on track.

Rhythm:

- **Weekly.** Monday: choose the packages. Friday: demonstrate, tag, update the status tables and the progress log.
- **Monthly.** Review benchmark trends and the stretch list.
- **Cut rule.** If a phase is two weeks late at its midpoint, cut stretch scope, never the hardening week. Scope moves; the gates do not.

Stretch list, in the order it is given up:

1. GPU performance tuning beyond the hot loops
2. The second work package of a domain in Phase 3 (R2, V2, U2)
3. The learned predictors and inference path in Phase 4 (E6/F6)

## 12. Risks and safeguards

| # | Risk | Safeguard |
|---|---|---|
| 1 | Scope outgrows one person | A fixed v1.0 scope, a stretch list, and the cut rule at each phase midpoint |
| 2 | Plausible but wrong code | Tests written from references first, a second assistant as checker, order tests in CI |
| 3 | Engine meets the layers too late | Contracts fixed in Phase 0, run records from Phase 1, an assessed two-strategy solve at M1 |
| 4 | Foundation keeps changing | Specify execution and view lifetimes before freezing storage APIs |
| 5 | Too little data to learn from | Rules are the baseline for v1.0; a learned predictor ships only if it beats them |
| 6 | GPU doubles the test surface | One execution interface, CPU and CUDA in CI from week 2, CUDA-specific code kept inside L1 |
| 7 | Reviews or reference exports exceed P0 capacity | Measure lead time weekly, sequence shared files, report a missed gate with outstanding evidence |
| 8 | AP at a limit masks errors at intermediate scales | Require independent kinetic comparisons along each claimed scale path |
| 9 | Trials consume the solve budget | Charge elapsed time before each dispatch and reserve remaining execution cost |
| 10 | Mutable unit files or unchecked Git steps authorise excess changes | S4.3 and S4.4 add trusted validation and recovery with lead oversight |

Risk 1 is the one most likely to occur. The response is always the same: protect the gates and the definition of done, and give up breadth from the stretch list.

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
| IMEX | Implicit–explicit time integration |
| Method card | Machine-readable description of what a kernel or solver can do and where it is valid |
| Run record | Machine-readable record of one solve: what was asked, what was chosen, error and cost |
| Minimum viable engine | The assessed two-strategy transport solve required at M1 |
| Gate | A dated checkpoint (M0 to M5) that is passed only on evidence |
| Reference | An earlier repository that is read and copied from but is not a dependency |
