# Architecture

This page owns module boundaries, real dependencies, ownership rules and
interface responsibilities. [modules.csv](modules.csv) is the only
source of module IDs, layers and tiers; the tables below are generated
from it and checked by `tools/imce-os validate`. Applications sit
outside the four layers: see [applications.md](applications.md). The
long-term [technology map](technology-map.md) is not binding.

Goals, scope and gates are in [PLAN.md](../PLAN.md). Build order and
first consumers are the nodes in `research/contexts/` ([OS.md](../OS.md)).

## 1. Layers

```text
            Applications (outside the four core targets)
   CLI   |   Web: problem editor, live simulation, strategy and evidence, replay   |   AI assistant
                     ↕  job directory + event stream + public Solve entry
   L4  Engine      imce_engine       request catalog select run assess record
                              ↓
   L3  Solvers     imce_solvers      ode elliptic evolution kinetic common
                              ↓
   L2  Kernels     imce_kernels      mesh quadrature algebra time space
                                     phase_space observe estimate multiscale
                              ↓
   L1  Foundation  imce_foundation   core runtime array linalg io metering records

   Offline research and training tools (python/) → versioned model files → validated predictors or candidates
```

| Industry level | Layer | Product form |
|---|---|---|
| Base software and components | Foundation | Numerical base library |
| Algorithms and kernels | Kernels | Algorithm library, SDK |
| Models and specialised solvers | Solvers | Stand-alone solvers |
| Integration and intelligent platform | Engine | Intelligent computing engine |
| Products and services | Applications | CLI, web platform, AI assistant, later domain software |

## 2. Rules R1–R12 (binding)

- **R1 Four layers, one repository.** Four core CMake targets. The
  application service, CLI, web front end and training tools are
  peripheral targets and do not change the core dependency direction.
- **R2 Dependencies point down; within a layer they form a real DAG.**
  No cycles. No abstraction without a consumer.
- **R3 Five things are kept apart:** technology category, logical module,
  source directory, build target and release feature. The technology map
  is not an instruction to create directories.
- **R4 One owner per algorithm,** decided by the interface it
  implements. Mathematical properties and multiscale categories are tags
  and conditions on a method card.
- **R5 Consumer-driven.** Every increment has a first real consumer,
  independent acceptance and traceable evidence. A directory is created
  only by an approved unit.
- **R6 Each layer is usable on its own.** Each layer has an external
  consumer test that links only that layer's public target. A solver's
  public entry does not depend on the engine. Kernels do not depend on a
  physical model.
- **R7 C++20 first.** Python is for research, reference data, training,
  repository tools and, once ADR 0013 is accepted, the local application
  service. The web front end holds no numerical logic.
- **R8 Assessment is authoritative.** Only evidence from the realised
  solve establishes that a target is met. A prediction, an indicator or
  any AI output alone never does.
- **R9 The normal path never looks up a reference.** Exact solutions and
  reference data are used only by benchmark drivers.
- **R10 Every cost counts.** Selection, trials, estimation, retries,
  transfers, preview and any AI inference that influences the strategy
  are charged to the request.
- **R11 Periphery never changes numbers.** Event subscription, preview
  rate, client state and the assistant never change algorithm
  parameters, step sequences or error verdicts.
- **R12 AI can be switched off.** Without AI or network, forms, CLI and
  every computation work.

The CPU/CUDA rule of [OS.md](../OS.md) binding rule 6 stays as written until
[ADR 0012](../decisions/0012-hybrid-execution.md) (Proposed) is accepted.

## 3. Modules

The 27 release-baseline modules describe responsibilities. They are not
a target to reach at M1, and a module's directory appears only with its
first approved unit. CLI, web, assistant and training tools are not
counted.

<!-- BEGIN MODULE TABLES (kept equal to modules.csv) -->
### Foundation (10)

| Module | Tier | Depends on | Responsibility |
|---|---|---|---|
| `foundation.core` | baseline | none | Types, Status and Result, assertions (named assert, not contract) |
| `foundation.runtime` | baseline | `foundation.core` | Memory spaces, buffers, devices, contexts, ParallelFor and ParallelReduce, synchronisation, explicit copies between spaces |
| `foundation.array` | baseline | `foundation.core`, `foundation.runtime` | Owning arrays, borrowed views, extent, stride, layout, generic element-wise operations |
| `foundation.linalg` | baseline | `foundation.array`, `foundation.runtime` | BLAS level 1, tridiagonal solve and needed vendor-library wrappers with shape, workspace and failure checks |
| `foundation.io` | baseline | `foundation.core`, `foundation.array` | JSON, data reading and writing, digests, provenance |
| `foundation.metering` | baseline | `foundation.core`, `foundation.runtime` | Monotonic clocks, work-count helpers, host and device resource measurement |
| `foundation.records` | baseline | `foundation.core`, `foundation.io` | Representation, versions, structural validation and serialisation of the three contracts |
| `foundation.sparse` | baseline | `foundation.array`, `foundation.runtime` | Sparse formats, conversions and Sparse BLAS on host and device |
| `foundation.random` | baseline | `foundation.array`, `foundation.runtime` | Random engines, distributions and low-discrepancy sequences |
| `foundation.fft` | baseline | `foundation.array`, `foundation.runtime` | Discrete Fourier, cosine and sine transforms |

### Kernels (11)

| Module | Tier | Depends on | Responsibility |
|---|---|---|---|
| `kernels.mesh` | baseline | `foundation.array` | Meshes, geometry and indexing |
| `kernels.quadrature` | baseline | `foundation.array` | Interval, periodic and phase-space quadrature |
| `kernels.algebra` | baseline | `foundation.linalg` | Linear and nonlinear solves, convergence control, preconditioning |
| `kernels.time` | baseline | `kernels.algebra` | Every algorithm that advances a state: explicit, implicit, IMEX, exponential, splitting, multirate; stability predicates; step mechanisms |
| `kernels.space` | baseline | `kernels.mesh`, `kernels.quadrature`, `kernels.algebra` | Spatial discretisation, discrete operators, fluxes, bases, reconstruction, mesh refinement mechanisms |
| `kernels.phase_space` | baseline | `kernels.space`, `kernels.quadrature` | Phase-space layout, moments, transport and remapping; no collision model |
| `kernels.observe` | baseline | `kernels.mesh`, `kernels.quadrature`, `kernels.phase_space` | Interpolation, sampling, norms, integrals, QoIs and structural diagnostics |
| `kernels.estimate` | baseline | `foundation.array`, `foundation.metering` | A posteriori indicators, estimators and certified-bound machinery through callbacks; error-related work counts |
| `kernels.multiscale` | baseline | `kernels.mesh`, `kernels.quadrature` | Reusable approximations, model transformations or couplings owned by no single discretiser; v1.0: 1D effective coefficient |
| `kernels.stochastic` | baseline | `foundation.random`, `kernels.quadrature` | Sampling estimators, polynomial chaos, random fields and sensitivity indices |
| `kernels.optimize` | baseline | `kernels.algebra` | Optimisation methods, operator calculus, adjoints and sensitivities |

### Solvers (6)

| Module | Tier | Depends on | Responsibility |
|---|---|---|---|
| `solvers.common` | baseline | `foundation.core` | Interfaces shared with identical meaning by two or more real models; extracted from A–C at X1 |
| `solvers.ode` | baseline | `solvers.common`, `kernels.time`, `kernels.observe`, `kernels.estimate` | Relaxation, fast–slow and oscillatory dynamical systems; first: relaxation (M1) |
| `solvers.elliptic` | baseline | `solvers.common`, `kernels.space`, `kernels.algebra`, `kernels.multiscale`, `kernels.observe`, `kernels.estimate` | Poisson, diffusion, heterogeneous media; first: heterogeneous diffusion (M2) |
| `solvers.evolution` | baseline | `solvers.common`, `kernels.time`, `kernels.space`, `kernels.observe`, `kernels.estimate` | Evolution of physical-space fields: parabolic, hyperbolic, reaction–diffusion; first: 1D reaction–diffusion (M3) |
| `solvers.kinetic` | baseline | `solvers.common`, `kernels.phase_space`, `kernels.time`, `kernels.observe`, `kernels.estimate` | Phase-space distribution models: transport, radiation, plasma, gas; first: free streaming and grey scattering (M4) |
| `solvers.inverse` | baseline | `solvers.common`, `kernels.optimize`, `kernels.stochastic`, `solvers.ode`, `solvers.elliptic`, `solvers.evolution` | Parameter identification, optimal control, Bayesian inversion and data assimilation |

### Engine (6)

| Module | Tier | Depends on | Responsibility |
|---|---|---|---|
| `engine.request` | baseline | `foundation.records` | Semantic validation, normalisation of declared scales and features, target and budget parsing |
| `engine.catalog` | baseline | `foundation.records`, `foundation.io` | Method card loading, versions, mathematical applicability and compatibility |
| `engine.select` | baseline | `engine.request`, `engine.catalog`, `foundation.metering` | Candidate generation, filtering, error and work/cost prediction, constrained selection |
| `engine.assess` | baseline | `foundation.records` | Pure function: realised result and error evidence plus targets and budget to a verdict |
| `engine.run` | baseline | `engine.select`, `engine.assess`, `solvers.ode`, `solvers.elliptic`, `solvers.evolution`, `solvers.kinetic`, `foundation.metering` | Execution, whole-request resource accounting, event publication, control loop and bounded retry |
| `engine.record` | baseline | `engine.run`, `foundation.records`, `foundation.io` | Run record persistence, replay, calibration data export |
<!-- END MODULE TABLES -->

Extensions, each needing a consumer and a decision: dense and sparse
providers in `foundation.linalg`; `foundation.inference` once a neural
model consumer is approved. Deferred: FFT, random numbers,
checkpointing and large field persistence.

## 4. Ownership rules

### Foundation

- `records` isolates the shared data interface. It holds no strategy,
  mathematical admissibility or visualisation, and may be packaged alone
  later. No other foundation module depends on it.
- Device transfer semantics belong to `runtime`; `fill` and element-wise
  operations to `array`; only true BLAS operations to `linalg`. Newton,
  Krylov, preconditioning and convergence control belong to
  `kernels.algebra`.
- `metering` distinguishes process peak, allocator statistics, actual
  device allocation and estimates.

### Kernels

- `time` and `space` do not depend on each other and are usable alone.
- `estimate` calls solves and observations through callbacks. Step and
  mesh control receive error information. There is no two-way dependency
  between `time`/`space` and `estimate`.
- Phase-space moments are implemented in `phase_space`; `observe` calls
  them as a QoI and does not reimplement them.
- An algorithm that advances a state belongs to `time`; one that produces
  a basis or a discrete operator belongs to `space`; only what is neither
  belongs to `multiscale`.
- AP, UA, conservation, positivity, entropy stability, hypocoercivity and
  well-balancing are **properties** with hypotheses, scale paths, norms
  and evidence, stated on the method card of a composition. Low cost,
  strong stability and high fidelity are objectives or constraints, not
  categories.

### Solvers

- Organisation: mathematical family → model → numerical strategy. Grey
  and frequency-dependent radiation both live in `kinetic/radiation`.
- A model is a few files: parameters and state, initial and boundary
  data, model-specific operators, algorithm composition, observations,
  solve entry. No common base class.
- A specialised collision operator stays in its model until a second
  consumer needs it in kernels.
- `evolution` and `kinetic` do not depend on each other.
- Each family exposes `Solve(model, strategy, context)`, callable without
  the engine, with an optional step observer (ADR 0013).

### Engine

```text
validate → enumerate → filter → predict → select
        → run { execute → assess → stop or retry }
        → record → return assessed result
```

- `assess` does not call the executor and owns no retry state; `run`
  calls `assess` and controls retries. Dependencies are acyclic.
- At M1 the engine is one directory: six groups of ordinary functions and
  the public `Solve` entry. CLI, web, Python bindings and agent access are
  thin adapters of that entry and never implement their own selector.
- The knowledge base is the set of method cards. No knowledge graph,
  plug-in system, distributed scheduler or online learning.
- A learned predictor is a replaceable prediction function in `select`;
  `record` exports versioned training data.
- v1.0 validates and normalises only the scales the user declares. It
  does not promise to discover unknown scales.

## 5. Error and cost

The evidence classes, rules E1–E5 and the two-level cost model are
defined in [error-and-cost.md](../mathematics/error-and-cost.md).
