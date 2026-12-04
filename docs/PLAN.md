# IMCE Plan

**One year to IMCE v1.0, the intelligent multiscale computing engine.**

| | |
|---|---|
| Version | v0.8 proposal, 4 December 2026 |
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
ADR 0011 proposes a replacement research sequence and release scope.
Wherever this plan differs from the accepted baseline at `eba8949`,
the change is a proposal pending the lead's decision on ADR 0011.
This includes the family layout, verification, release gates, capacity
and cuts. Until acceptance the earlier approved roadmap governs.
S5 field tables require separate review under ADR 0005.

## 1. Goal

By 5 December 2027: **IMCE v1.0**, a first version of the intelligent multiscale computing engine for problems with multiple temporal or spatial scales.

The engine's contract:

| Given | Returns |
|---|---|
| A mathematical problem: model, conditions, quantities of interest | A solution strategy: the chosen mathematical approximation, numerical method, configuration and device |
| A target accuracy: tolerated error and required confidence | Computed results: the quantities of interest |
| A compute budget: time limit, hardware, cost | An error and cost assessment: what the answer cost and how far to trust it |

Engine selection keeps the requested mathematical problem and its targets fixed.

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
| 8 | Focus | Kinetic simulation under ADR 0001. ADR 0011 proposes broadening this focus. BGK remains the gas application. |
| 9 | Later | Reducing BGK to Euler or Navier–Stokes in the regions where that is valid is future work, outside v1.0. |

To revisit:

- **At gate M1 (7 March 2027):** whether build policy, developer tools or the C++ foundation should become their own `ICMTeam` repositories. Reasons to split are staged publication, a second consumer, or an interface that has been stable for a full release.
- **Before publishing (package H2):** check licence notices for carried-over code, confirm the history holds no secrets, and restrict the GPU runner to lead-reviewed, explicitly authorised source and workflow revisions.

## 3. Proposed release scope

Ship one assessed calculation in each of four problem families under a
common command-line interface. P1 isolates temporal behaviour. P2 isolates
spatial approximation. P3 tests their interaction on one evolution PDE.
P4 reuses those capabilities for grey two-direction kinetic transport
with scattering. Preserve thin, intermediate and diffusive reference
tests. Retain radiation, plasma and BGK as long-term applications.

| Stage | Release baseline | Research extensions |
|---|---|---|
| A · Temporal | A scalar fast layer, two generic integrators, stability, step and error control | Coupled fast–slow, nonlinear relaxation, multirate and highly oscillatory systems. Compare higher-order explicit/implicit RK, BDF, IMEX, exponential and splitting methods, adaptive steps, multirate, AP and uniformly accurate integration. |
| B · Spatial | One periodic 1D elliptic coefficient, direct and homogenised strategies, observable-dependent mesh selection | Nonperiodic media, contrast, boundary/internal layers and local fine structures. Compare FD, FV, FE, DG, numerical homogenisation, MsFEM, HMM, localised methods, mesh adaptation, domain decomposition and multilevel preconditioning. |
| C · Coupled | One 1D manufactured evolution PDE with independent spatial and temporal scales | Splitting, adaptive space–time control and assessed model reduction |
| D · Kinetic | Periodic free transport and one grey scattering application with three regime-dependent compositions | Frequency-dependent radiation, VP, VPFP and 1D/2D BGK retain their catalogue entries and verification requirements |

Target CPU and single-node CUDA with lead-authorised tests. Require parity
for shipped numerical paths. Python bindings, agent access, additional
dimensions, provider breadth and learned predictors require measured spare
capacity. Kinetic–fluid coupling, full 3D, multi-GPU and new physical
domains remain outside the release. The second and third kinetic
applications move out of the mandatory year-one scope, subject to lead approval.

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
| inference | Load a versioned predictor and evaluate features in C++ | Accepted runtime if a learning experiment proceeds |

Before publishing array or linalg interfaces, F3 and F1 agree ranks,
strides, lifetime through completion, legal host/device access and how
errors surface at synchronisation. Test a host view, a device transfer
and a reduction. L2 receives provider-neutral operations. K3 owns PDE
residuals, preconditioners and stopping rules.

### 4.2 Numerical composition (L2 and L3)

L2 groups algorithms by capability. Temporal steppers consume a right-hand
side and, for implicit stages, an algebraic residual/solve. Spatial
operators consume a mesh, coefficient, trial data and boundary treatment.
Algebraic algorithms own residual tolerances and convergence. Multiscale
approximation supplies a declared approximation and its hypotheses.
Error estimation and adaptation use observations and work measurements.
Keep the time and space interfaces independently usable. Kinetic operators
add phase-space quadrature, transport, characteristic remapping, collisions,
sources, moments and micro–macro decompositions at their first use.

L3 owns each mathematical model, its natural state, initial or boundary
data, algorithm composition, QoIs and assessment. An ODE solver needs no
mesh. An elliptic solve needs no stepper. Evolution and kinetic solvers
compose the same spatial and temporal operations when compatible. FD,
DG, SLDG, IMEX and splitting can share projection, flux or step stages.
Attach AP, stability and uniform accuracy claims to an actual composition
on its declared scale path. Test intermediate regimes independently.

Fix contract joins, sign conventions, view lifetimes, execution spaces
and completion behaviour before use. Start with typed functions on each
actual state. Extract a shared C++ interface when two consumers agree
on stage and boundary semantics. Create family directories as needed.

### 4.3 Strategy optimisation (L4)

For mathematical problem $P$ choose an admissible strategy $s$ that
minimises end-to-end cost $C(P,s)$ under $E_j(P,s)\le\tau_j$ for
every QoI and resource usage within each budget. Use predicted wall
time to rank the finite candidate set and measured total time for
comparison. Time is cumulative and memory limits apply to peaks.

A candidate names an approved model approximation, method, parameters,
algebraic solver and device as applicable. Temporal choices include
integrator, step and order. Spatial choices include discretisation, mesh
and degree. Kinetic cases may add velocity, angular and frequency grids.
Keep the requested physical model fixed when comparing approximations.
Terms for model, temporal, spatial, velocity/angular, algebraic and
splitting errors can contribute to one QoI. To bound their sum, specify
a valid decomposition, common observable and norm, stability/propagation
factors and any interactions. Otherwise assess total error directly.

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
  foundation/    L1: containers, execution, providers, IO and contracts
  kernels/       L2: algorithm kernels
  solvers/       L3: ODE, elliptic, evolution and kinetic problem families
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
| [escapetiger/MdeMat](https://github.com/escapetiger/MdeMat) | 1.0.0 | MIT | MATLAB toolbox: finite difference, finite element, spectral, DG and SLDG, ODE and DAE time integration, splitting, low-rank, with plasma and radiation applications | Source of independent reference results where the corresponding method or model exists. Stays in MATLAB. |
| [escapetiger/MdeCpp](https://github.com/escapetiger/MdeCpp) | last change July 2026 | Apache-2.0 by agreement of its authors (file to be updated in S1) | First C++ port: arrays with CPU and GPU memory, algebra, mesh, geometry, finite elements, quadrature, time integrators, kinetic states, six 1D mini-apps | Reference for the numerics to carry over |
| [AI4SciComp/asc-cpp](https://github.com/AI4SciComp/asc-cpp) | 1.0.0 | Apache-2.0 | C++20 foundation: core, utilities, expression, dense, sparse, random. BLAS routines are serial reference implementations. CUDA components are experimental. | Reference for the L1 arrays |
| [AI4SciComp/asc-cmake](https://github.com/AI4SciComp/asc-cmake) | 0.1.0 | Apache-2.0 | Reusable CMake build policy | Build policy to adopt into `cmake/` |
| [AI4SciComp/asc-py](https://github.com/AI4SciComp/asc-py) | 0.1.0 | Apache-2.0 | Array bridge across NumPy, PyTorch and JAX | Reference for the training side |
| [AI4SciComp/asc-os](https://github.com/AI4SciComp/asc-os) | 0.1.0 | Apache-2.0 | Research records and agent contexts | Reference for the workflow |
| [AI4SciComp/asc-devtools](https://github.com/AI4SciComp/asc-devtools) | 1.0.0 | Apache-2.0 | Command-line tool for work across repositories | Not needed while there is one repository |

asc-cpp and MdeCpp overlap in arrays, devices and expressions. The port map (package S6) picks one source for each module and marks every module as port, rewrite or drop.

## 7. Timetable

Week 1 starts Monday 7 December 2026. Each gate below requires reviewed
evidence. The date remains a target if a prerequisite slips.

| Gate | Weeks | Date in 2027 | Deliverable |
|---|---|---|---|
| M0 | W1–4 | 3 January | Setup, general contracts, port map and independent references |
| M1 | W5–13 | 7 March | An intelligent temporal solve and CPU/CUDA execution conformance |
| M2 | W14–26 | 6 June | An intelligent spatial solve and numerical parity |
| M3 | W27–39 | 5 September | One joint space–time solve |
| M4 | W40–48 | 7 November | Scale-dependent kinetic strategy selection |
| M5 | W49–52 | 5 December | Independent verification and IMCE v1.0 release |

## 8. Work packages

All downstream gates and units here are proposed under ADR 0011.
The [task index](tasks/README.md) tracks specified units. Later entries
are planning envelopes. At the preceding gate the lead approves one-
to three-day units with paths, dependencies and independent oracles.

### Phase 0 · Setup and contracts

| ID | Package | Acceptance | Status |
|---|---|---|---|
| S0 | Architecture review | Lead decides ADR 0011 and release scope | In progress |
| S1 | Toolchain, providers, licences | Decision and provenance records | In progress |
| S2 | Repository and policy | Licence, rules and policy tests | In progress |
| S3 | CPU/CUDA skeleton | Green layer tests and S3.4 exact-revision GPU admission | Not started |
| S4 | Unit workflow | S4.1 reviews early runs at M0. S4.3 and S4.4 verify trusted enforcement and recovery in W5–6 | In progress |
| S5 | General contracts | Approved examples across four families, usable target and card joins, outcome mutations | Not started |
| S6 | Reference port map | Pinned sources, licences and first consumers including ODE and elliptic operators | Not started |
| S7 | Benchmark catalogue and exports | Independent A–D oracles, original kinetic checks, recorded provenance and any missing references | Not started |

### Phase 1 · Temporal multiscale computing

| ID | Window | Delivery | Status |
|---|---|---|---|
| F3 | W5–6 | Review execution and dispatch the L2 difference on CPU and CUDA | Not started |
| F1 | W7–8 | Own arrays and provide the first dense operation after F3 conformance | Not started |
| F4 | W8 | Read physical inputs and provenance through F1 views | Not started |
| F5 | W9 | Emit replayable records from F4 input | Not started |
| I1 | W9–12 | Wire two L2 steppers, L3 observations and the L4 rule through one CPU solve | Not started |
| F7 | W13 | Verify rejection, retry, assessment, conformance and replay | Not started |

[Phase 1 units and dependencies](tasks/PHASE1_OUTLINE.md)

M1 requires endpoint and initial-layer accuracy across four scales,
step stability, scale-dependent method or step choice, both successful
and failed requests, real costs and replay. Measure implicit stage work
and the trade-off between stable steps and accuracy. Keep the CPU solve
and the trusted CPU/CUDA L2 difference test. Time and memory caps remain
provisional until calibrated on the designated host.

### Phases 2–5 · Expansion through consumers

The previous gate approves the following groups. Each arrow orders
work within a package. A reference to an earlier delivery names the
specific prerequisite. Benchmark drivers live outside the four targets
and call the engine through its normal entry point.

| ID | Window | Units and acceptance | Status |
|---|---|---|---|
| F2 | W14–16 | After F1/F3, expose a provider solve → test hand-checked systems on CPU/CUDA | Not started |
| K1 | W14–17 | Conservative spatial flux → verify design order and flux balance | Not started |
| K3 | W16–17 | Assemble K1 operators → bound algebraic residuals using F2 solves | Not started |
| B1 | W18–22 | K1/K3 → fine elliptic solve → effective-coefficient solve → common observations verified against both references | Not started |
| K7 | W23–25, W32–36, W46 | Use B1 and I1 records to assess model and spatial error. Add coupled and kinetic evidence when C1 and R1 deliver their operators | Not started |
| E1 | W23–25 | Extend I1 semantic checks to validate families, coefficients and admissible scale paths | Not started |
| E2 | W23–25 | Resolve versioned B1 cards → use E1/K7 in the spatial policy comparison. Require the macro/local switch, parity and M1 numerical comparison on CUDA | Not started |
| K2 | W27–30 | Reuse I1 steppers on a semidiscrete spatial state → verify time order | Not started |
| C1 | W29–32 | Compose B1 operators and K2 on the manufactured reaction–diffusion case. Verify separate spatial and temporal orders and CPU/CUDA parity | Not started |
| E4 | W32–35 | Consume C1 and K7 observations → rank joint step/mesh pairs along separate and coupled scale paths | Not started |
| E5 | W35–36 | Execute E4 choices, monitor resources and retry within the remaining budget | Not started |
| X1 | W37–38 | Replay A–C. Compare against tested feasible pairs. Freeze only shared interfaces exercised by these families | Not started |
| K4 | W40–42 | After X1, upwind → Lax–Wendroff transport with translated-field order and parity | Not started |
| K5 | W43–46 | Compose K4 with explicit, IMEX and diffusion-AP scattering. Check their declared stability and the fixed-grid diffusion limit | Not started |
| R1 | W42–47 | Wrap K4 with grey data and exact cosine moment → apply K5 → run the K7 sweep. Require a measured feasible switch against finite-scale references | Not started |
| E7 | W47 | Command-line replay and frozen policy comparisons across released cases | Not started |
| H1 | W49 | Independent target, cost, failure and reproduction tests on held-out groups | Not started |
| H2 | W50 | Clean installation, robustness, provenance and licence audit | Not started |
| H3 | W51 | Reproducible examples with method cards and the reviewed benchmark report | Not started |
| H4 | W52 | Lead reviews H1–H3, approves publication and tags v1.0 | Not started |

Preserve R2 (frequency-dependent radiation), V1/V2 (VP/VPFP) and U1/U2
(1D/2D BGK) as deferred packages with their S7 catalogue. K6 subdomain
coupling, further sparse/FFT providers and F4 checkpointing wait for a
funded consumer. E3 calibration from eligible run records and E6 learning
through F6 require capacity and independent improvement over the frozen
rule. Start with an analytical work estimate and a separate calibration
set. No implementation unit starts on a proposal alone.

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

- **Reference results:** Use exact solutions, independent flux quadrature, manufactured sources and pinned MdeMat exports as appropriate. Keep reference data in `benchmarks/`, independent of production C++.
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

These gate criteria and capacity allocations are proposed under ADR 0011.
The lead records gate status here. M0.1 supplies the first gate report.

| Gate | Phase | Required evidence | Status |
|---|---|---|---|
| M0 | P0 | Reviewed contracts, oracles and CPU/CUDA skeleton | Not started |
| M1 | P1 | Assessed temporal choice and L2 CPU/CUDA execution | Not started |
| M2 | P2 | Finite-scale spatial evidence and QoI-dependent choice | Not started |
| M3 | P3 | Joint mesh/step comparison and cross-family replay | Not started |
| M4 | P4 | Free transport, scattering choices and parity | Not started |
| M5 | P5 | Independent evaluation and lead publication | Not started |

Later gate reports name the
exact revision, outstanding evidence and the next approved units.

| Phase | Weekdays | Implementation | Independent/lead review and repair | Integration, parity and hardening |
|---|---:|---:|---:|---:|
| P0 | 20 | 8 | 8 | 4 |
| P1 | 45 | 29 | 8 | 8 |
| P2 | 65 | 36 | 15 | 14 |
| P3 | 65 | 33 | 16 | 16 |
| P4 | 45 | 23 | 10 | 12 |
| P5 | 20 | 4 | 7 | 9 |

These are lead-day envelopes, including coordination of Claude's
implementation and Codex's independent review. P5 implementation is
reserved for fixes. Unit effort and elapsed lead days measure different
things. P0 includes commissioned work before W1. Its remaining work,
two-slot limit and critical chain are quantified in the task index.
Re-estimate weekly using recorded throughput and actual host availability.

P1's 32 unit-days include three for F7.1/M1.1. The 13 days outside those 32 fund
review and integration. In P2 reserve implementation days of 10 for
F2/K1/K3, 14 for B1 and 12 for K7/E1/E2 and the selection exercise.
In P3 allow 12 for K2/C1, 15 for K7/E4/E5 and six for X1. In P4 allow
eight for K4/free transport, 12 for K5/R1 and three for E7. Reuse
the earlier integrators, provider calls, cost hooks and policy. P5
allows one week each for H1–H4. Reserve W13, W26, W39 and W48 for
integration reruns, repairs and gate review. Feature work ends before
those weeks. M0 gates M1. The serial scientific path is I1 → B1 → C1 →
K4/K5/R1 → H1. Serial review, independent reference work and trusted
GPU access constrain this path even when another assistant is available.

Review estimates at each midpoint and at every gate. If forecast slip is
two weeks, drop GPU tuning and extra interfaces, learned inference and
additional algorithms or applications before spending the hardening
reserve. M2 and M3 each deliver one 1D family only. If the single M4
application or the core A/B gates still cannot fit, present measured
shortfall and a release-scope/date decision to the lead. A missed
mathematical or parity gate remains open. M5 requires per-QoI evidence,
total costs and reproducible assessed choices for A–D, including both M4
experiments, plus the independent evaluation in section 10.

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
| 11 | A terminal value hides an unresolved layer or a mean hides a bad gradient | Measure the layer and finite-scale local gradient separately from the endpoint and mean |
| 12 | Error sources interact in a coupled PDE | Verify both refinement directions, then measure total error on a coupled path |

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
| Minimum viable engine | The assessed two-integrator relaxation solve proposed for M1 |
| Gate | A dated checkpoint (M0 to M5) that is passed only on evidence |
| Reference | An earlier repository that is read and copied from but is not a dependency |
