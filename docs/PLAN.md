# ICM Plan

**One year to IMCE v1.0, the intelligent multiscale computing engine.**

| | |
|---|---|
| Version | Draft v0.6, 4 December 2026 |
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

## 1. Goal

By 5 December 2027: **IMCE v1.0**, a first version of the intelligent multiscale computing engine for kinetic simulation of radiation, plasma and fluids.

The engine's contract:

| Given | Returns |
|---|---|
| A mathematical problem: model, conditions, quantities of interest | A solution strategy: the chosen model, scheme and configuration |
| A target accuracy: tolerated error and required confidence | Computed results: the quantities of interest |
| A compute budget: time limit, hardware, cost | An error and cost assessment: what the answer cost and how far to trust it |

Every layer, work package and gate is justified by how it helps the engine honour this contract.

## 2. Decisions (binding, made 4 December 2026)

| # | Topic | Decision |
|---|---|---|
| 1 | Licence | Apache-2.0 for everything in `imce`. All MdeCpp authors have agreed to Apache-2.0. |
| 2 | Language | C++ first (C++20). Python only for model training and as a binding. `asc-xde` and `asc-no` do not feed IMCE. |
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

Radiation, plasma and fluid problems share one structure: a kinetic equation with a scale parameter (optical thickness, collisionality, Knudsen number). Version 1.0 stays kinetic and chooses how to resolve that scale.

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

Four layers, built from the bottom up in this order. Each layer depends only on the layers below it.

| Layer | Name | Contents |
|---|---|---|
| L4 (built last) | Computing engine (IMCE) | Problem specification, method library, error and cost predictors, strategy selector, execution and assessment |
| L3 | Specialised solvers | Radiative transfer, plasma kinetics, gas kinetics (BGK), each with more than one scheme to choose from |
| L2 | Algorithm kernels | Discretisation, time integration, linear and nonlinear solves, transport and asymptotic-preserving kernels, domain decomposition |
| L1 (built first) | Foundation interface | One interface to arrays, linear algebra, CPU and GPU execution, data and AI runtime |

Across all layers:

- **AI support:** records and inference in L1, learned selection in L4.
- **Verification:** MdeMat references and a benchmark suite.
- **Software engineering:** C++20, Apache-2.0, CPU and GPU tests.
- **Intellectual property:** papers, software registration.

### 4.1 Foundation interface (L1)

The foundation wraps third-party software behind one interface. It does not rewrite it.

| Component | Contents |
|---|---|
| Arrays and linear algebra | Dense and sparse arrays carried over from asc-cpp, with fast BLAS, LAPACK, solver and FFT providers on CPU and GPU |
| CPU and GPU execution | One execution interface for CPU threads and CUDA. Kernels are written once and tested on both. |
| Data and I/O | Configuration, HDF5 checkpoints, mesh import, field output for standard visualisation tools |
| AI data | Run records and dataset export. Every solve writes what was asked, what was chosen, the error and the cost, in one schema. |
| AI runtime | Model inference in C++: trained models loaded from a portable format, zero-copy tensors, Python bindings for training loops |
| AI agents | Machine-readable method cards and problem specifications that both the selector and AI agents can read |

Training stays in Python. Inference and records live in C++. Distributed memory is not in v1.0 but is reserved in the interface. CUDA-specific code is kept inside L1. Third-party libraries are chosen in package S1.

### 4.2 Inside the engine (L4)

1. **Problem:** model, accuracy target and compute budget.
2. **IMCE core:**
   - *Method and model library:* kernels, solvers and their validity ranges.
   - *Error and cost predictors:* estimate each option before running.
   - *Strategy selector:* picks model, scheme, mesh and hardware.
3. **Execution:** kernels and domain solvers run the chosen plan.
4. **Assessment:** measured error and cost against the targets.

Feedback loop: the run history returns to the core and improves the predictors and the selector.

Version 1.0 starts with rules and classical error estimators. Learned predictors are added in Phase 4 and kept only if they beat the rules.

### 4.3 Engine contracts

Three contracts are fixed in Phase 0 (package S5), so that every kernel and solver is built to fit the engine's loop. The field lists below are **Proposed** starting points for S5.

| Contract | Purpose | Proposed contents |
|---|---|---|
| Problem specification | What the user asks for | Equation family and parameters, domain and dimensions, initial and boundary data, quantities of interest, accuracy target, budget (time, hardware) |
| Method card | What a kernel or solver can do | Identifier and version, problem families covered, validity range in the scale parameter, formal order, stability limits, cost model, CPU and GPU support, tunable parameters |
| Run record | What happened in one solve | Problem specification, chosen method and configuration, hardware, measured error or error estimate, wall time and memory, software version, outcome |

Rules for the contracts:

- Each has a versioned schema, and files are validated against it in CI.
- A kernel or solver is not finished until it has a method card and writes a run record.
- A change to a schema needs a decision record (section 9.4).

## 5. Repository

### 5.1 Layout of `ICMTeam/imce`

```text
imce/
  foundation/    L1: arrays, execution, data, ai/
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
| P1 · Foundation interface | W5–W13 | 4 Jan – 7 Mar 2027 | M1 | foundation v0.1 |
| P2 · Algorithm kernels | W14–W26 | 8 Mar – 6 Jun 2027 | M2 | kernels v0.2 |
| P3 · Specialised solvers | W27–W39 | 7 Jun – 5 Sep 2027 | M3 | solvers v0.3 |
| P4 · Computing engine | W40–W48 | 6 Sep – 7 Nov 2027 | M4 | IMCE v0.9 |
| P5 · Harden and release | W49–W52 | 8 Nov – 5 Dec 2027 | M5 | IMCE v1.0 |

Two things run across the bottom-up order:

- The engine's contracts are fixed in Phase 0, so every lower layer is built to fit them.
- A small tracer run at the end of Phase 2 exercises the whole path once, well before the engine phase begins.

## 8. Work packages

Status values: `Not started`, `In progress`, `Done`, `Cut`. A package is `Done` only when its "Done when" condition is shown by evidence.

### Phase 0: Setup and contracts (W1–W4, 7 Dec – 3 Jan)

| ID | Work package | Weeks | Done when | Status |
|---|---|---|---|---|
| S1 | Close decisions, pick libraries, relicense MdeCpp | W1 | Decision records merged | Not started |
| S2 | ICMTeam: create imce with its licence and rules | W1 | Private repository, Apache-2.0 | In progress |
| S3 | Skeleton, CPU and GPU CI, dependency tests | W1–W2 | Empty layers build and test on both | Not started |
| S4 | Agent workflow: instructions, package template | W2 | First package done end to end | Not started |
| S5 | Contracts v0: problem spec, method card, run record | W2–W3 | Schemas versioned and validated | Not started |
| S6 | Port map from asc-cpp, MdeCpp and MdeMat | W3 | Each module: port, rewrite or drop | Not started |
| S7 | Benchmark list v0 for radiation, plasma and fluid | W3–W4 | Reference data exported from MdeMat | Not started |

**Exit M0, 3 January 2027:** the IMCE repository is live in ICMTeam, the skeleton is green on CPU and GPU, and the contracts, port map and benchmark list are fixed.

Notes:

- S3 registers the lead's computer (RTX 3060) as the machine that runs the CUDA tests. That runner should only run trusted code, which holds while the repository is private.
- S4 sets up the working model of section 9, so that the first real package in January already follows it.

### Phase 1: Foundation interface (W5–W13, 4 Jan – 7 Mar)

| ID | Work package | Weeks | Done when | Status |
|---|---|---|---|---|
| F1 | Arrays and dense linear algebra from asc-cpp, FFT | W5–W6 | Conformance tests, speed baselines | Not started |
| F2 | Sparse matrices, direct and Krylov solver interface | W6–W7 | Solves the reference systems | Not started |
| F3 | Execution on CPU threads and CUDA, GPU providers | W7–W9 | Same results on CPU and GPU | Not started |
| F4 | Data and I/O: config, HDF5, mesh import, output | W9–W10 | Checkpoint and restart reproduce runs | Not started |
| F5 | AI data: run records and dataset export | W10 | Records load in Python | Not started |
| F6 | AI runtime: C++ inference and Python bindings | W11–W12 | Train in Python, infer in C++ | Not started |
| F7 | Hardening, documentation, release | W13 | foundation v0.1 tagged | Not started |

**Exit M1, 7 March 2027:** the same tests pass on CPU and GPU. A run record written in C++ trains a toy model in Python, which C++ then loads and evaluates.

Notes:

- F3 is the largest package. asc-cpp marks its CUDA components experimental at 1.0.0, and this plan needs CUDA supported, so that every later kernel is written once and runs on both.
- F5 and F6 are the AI support in the foundation layer: the data path out of C++ and the model path back in.
- GPU tests and benchmarks are sized for the RTX 3060.

### Phase 2: Algorithm kernels (W14–W26, 8 Mar – 6 Jun)

| ID | Work package | Weeks | Done when | Status |
|---|---|---|---|---|
| K1 | Grids, phase space, DG and FD spaces, quadrature | W14–W16 | Design order on test functions | Not started |
| K2 | Time stepping: explicit, implicit, IMEX, splitting | W16–W18 | Design order on stiff tests | Not started |
| K3 | Linear and nonlinear solves with preconditioners | W18–W19 | Iteration counts within bounds | Not started |
| K4 | Kinetic transport: DG and semi-Lagrangian schemes | W19–W21 | Matches MdeMat references | Not started |
| K5 | Asymptotic-preserving: IMEX and micro–macro | W21–W23 | Correct limit as the scale vanishes | Not started |
| K6 | Domain decomposition across subdomains | W23–W24 | Coupled run matches single run | Not started |
| K7 | Error and cost hooks, method cards, hardening | W25–W26 | kernels v0.2 tagged | Not started |

**Exit M2, 6 June 2027:** every kernel passes on CPU and GPU. Tracer: a rule chooses between two kernels on a 1D transport test and writes a run record.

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

**Exit M3, 5 September 2027:** each domain offers at least two kinetic scheme options, with a method card and accuracy and cost measured on CPU and GPU.

Notes:

- All three solvers are kinetic. Limits appear here only as tests.
- Each domain gets at least two scheme options (for example different transport or time-stepping kernels), so the engine has a real choice to make.
- If the phase runs late, the second package of a domain is the stretch item, not the hardening week.

### Phase 4: Computing engine (W40–W48, 6 Sep – 7 Nov)

| ID | Work package | Weeks | Done when | Status |
|---|---|---|---|---|
| E1 | Problem specification, validation, regime detection | W40 | Rejects ill-posed specs with reasons | Not started |
| E2 | Method library: registry of method cards | W41 | Lists valid options per problem | Not started |
| E3 | Error and cost predictors calibrated on run records | W42–W43 | Prediction error is measured | Not started |
| E4 | Selector under accuracy and budget constraints | W43–W44 | Matches the best-known option | Not started |
| E5 | Executor, monitoring, assessment and fallback | W45 | Recovers when a target is missed | Not started |
| E6 | Learned predictors served through L1 inference | W46 | Beats the rule baseline, or is dropped | Not started |
| E7 | Command line, Python and agent interfaces; hardening | W47–W48 | IMCE v0.9 tagged | Not started |

**Exit M4, 7 November 2027:** on the benchmark suite, IMCE meets the accuracy target within budget, and its choices are compared with the best-known option.

Notes:

- Rule-based prediction and selection come first and define the baseline.
- The learned predictors in E6 are trained on the run records collected since Phase 1.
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
- **Trust:** every result carries an error estimate, a cost and a reproducible record.

No features are added in this phase. Held-out cases are problems inside the three domains that were not used to tune the rules or train the predictors.

## 9. Working model

The lead is the architect and the reviewer. The two assistants implement and check each other.

### 9.1 Life of a work package

| Step | Who | What |
|---|---|---|
| 1 · Specify | Lead | Write the mathematics, the interface and the acceptance tests |
| 2 · Implement | Assistant A | Write the code against the written package |
| 3 · Verify | Assistant B and CI | Review the change; CI runs the order and reference tests |
| 4 · Review | Lead | Read the diff and the evidence, then merge or return |
| 5 · Record | An assistant | Update the decision log and the progress table |

The roles of the two assistants swap freely: whichever did not write a change reviews it.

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

## 11. Progress control

Six gates. A phase is finished when its evidence exists, not when its weeks are used up.

| Gate | Date | Release | Evidence at the gate | Status |
|---|---|---|---|---|
| M0 | 3 Jan 2027 | Skeleton and contracts | CI green on CPU and GPU; schemas fixed | Not started |
| M1 | 7 Mar 2027 | foundation v0.1 | CPU and GPU conformance; AI round trip | Not started |
| M2 | 6 Jun 2027 | kernels v0.2 | Order and limit tests; tracer run | Not started |
| M3 | 5 Sep 2027 | solvers v0.3 | Three-domain report on CPU and GPU | Not started |
| M4 | 7 Nov 2027 | IMCE v0.9 | Targets met on the benchmark suite | Not started |
| M5 | 5 Dec 2027 | IMCE v1.0 | Held-out evaluation; repository public | Not started |

Rhythm:

- **Weekly.** Monday: choose the packages. Friday: demonstrate, tag, update the status tables and the progress log.
- **Monthly.** Review benchmark trends and the stretch list.
- **Cut rule.** If a phase is two weeks late at its midpoint, cut stretch scope, never the hardening week. Scope moves; the gates do not.

Stretch list, in the order it is given up:

1. GPU performance tuning beyond the hot loops
2. The second work package of a domain in Phase 3 (R2, V2, U2)
3. The learned predictors in Phase 4 (E6)

## 12. Risks and safeguards

| # | Risk | Safeguard |
|---|---|---|
| 1 | Scope outgrows one person | A fixed v1.0 scope, a stretch list, and the cut rule at each phase midpoint |
| 2 | Plausible but wrong code | Tests written from references first, a second assistant as checker, order tests in CI |
| 3 | Engine meets the layers too late | Contracts fixed in Phase 0, run records from Phase 1, a tracer run at M2 |
| 4 | Foundation keeps changing | Start from asc-cpp's tested modules; change L1 interfaces only at phase gates |
| 5 | Too little data to learn from | Rules are the baseline for v1.0; a learned predictor ships only if it beats them |
| 6 | GPU doubles the test surface | One execution interface, CPU and CUDA in CI from week 2, CUDA-specific code kept inside L1 |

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
| Asymptotic-preserving (AP) | A scheme that stays stable and accurate as the scale parameter vanishes and then reduces to a scheme for the limit model |
| BGK | The Bhatnagar–Gross–Krook relaxation model of the Boltzmann equation |
| DG, SLDG | Discontinuous Galerkin; semi-Lagrangian discontinuous Galerkin |
| IMEX | Implicit–explicit time integration |
| Method card | Machine-readable description of what a kernel or solver can do and where it is valid |
| Run record | Machine-readable record of one solve: what was asked, what was chosen, error and cost |
| Tracer | A minimal end-to-end run of the engine's loop, used at gate M2 |
| Gate | A dated checkpoint (M0 to M5) that is passed only on evidence |
| Reference | An earlier repository that is read and copied from but is not a dependency |
