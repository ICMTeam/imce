# Error evidence and cost

This page defines what IMCE may claim about the error and cost of a
computation. It is binding from M1 (PLAN section 3.1). Field-level
representation in the contracts is decided in ADR 0005 (S5).

## 1. Evidence classes

| Evidence | Use | Can establish that a target is met |
|---|---|---|
| Prediction | Ranking and trials before computing | No |
| Indicator | Adaptivity and ranking | No |
| Posterior estimate | An estimate whose applicability predicate holds, independently validated, with a calibrated safety factor | Yes, reported as "met according to the estimate" |
| Certified bound | An upper bound with a mathematical argument whose hypotheses were checked | Yes |
| Reference error | Benchmarks and verification only | Only in benchmark mode |

Error sources (model, time, space, algebra, velocity/angle, splitting)
are orthogonal to the evidence class. A decomposition is not required.
Components are added only when a valid decomposition, a propagation
estimate and a common metric exist. Otherwise total error is assessed
directly.

## 2. Outcomes

Six outcomes: `target_met`, `target_missed`, `budget_exceeded`,
`infeasible`, `assessment_unavailable`, `failed`. A user cancellation is
`failed` with reason code `cancelled` until ADR 0005 decides whether it
becomes a separate outcome.

- "The estimated bound exceeds the tolerance" is not "the true error
  exceeds the tolerance".
- "Not shown to be feasible" and "shown to be infeasible" are reported
  separately. Infeasibility is relative to the searched set and the
  stated constraints.

## 3. Rules E1–E5

- **E1** Every estimator declares an applicability predicate on its
  method card. If the predicate fails, the result is
  `assessment_unavailable` and no number is given.
- **E2** Estimators act on the QoI's **observation operator** (sampling
  and interpolation included), not on step nodes.
- **E3** The effectivity index (estimate / true error) is reported per
  regime on independent exact-solution cases: minimum, median, maximum.
  Safety factors are set on a calibration set disjoint from the test set.
- **E4** False successes (estimate ≤ tolerance, true error > tolerance)
  and false failures are counted separately from M1 on.
- **E5** An embedded difference is not the global error of the
  higher-order solution. An energy-norm bound is not a pointwise
  gradient bound. AP is not UA and says nothing about intermediate
  scales by itself.

A finite sample of effectivity indices describes the estimator on those
cases. It is not a proof of reliability.

## 4. Requirements per gate

| Gate | Requirement |
|---|---|
| M1 | Global step doubling or multi-resolution comparison on the chosen QoI. The Heun–Euler 2(1) embedded difference is used only for local step control. Cover non-stiff, stiff and Δt/ε ≈ 1 |
| M2 | Control of spatial and algebraic error. A coarse model carries computable, QoI-related model-error evidence (residual, corrector or a bound with hypotheses); otherwise it cannot be marked as meeting a target |
| M3 | Independent refinement in time and space, controlled algebraic error, a test of the coupled error estimate |
| M4 | Space–time and phase-space error assessment of kinetic QoIs; independent checks across scales |

Long-term research aim: under stated hypotheses, norms and QoIs, find
estimates uniform in the scale, $c\,E^\varepsilon\le\eta^\varepsilon\le C\,E^\varepsilon$.
Not claimed until proved.

### Pre-implementation check for M1

An independent script (S0.2 review, not an IMCE run) on benchmark A with
backward Euler on $[0,1]$, $N$ steps, compared $|u_N-u_{2N}|$ with the
true endpoint error of $u_{2N}$:

| ε | N = 10 | N = 20 | N = 100 |
|---|---:|---:|---:|
| 1 | 0.97 | 0.99 | 1.00 |
| 0.1 | 0.72 | 0.90 | 0.99 |
| 0.01 | 1.05 | 1.02 | 1.01 |
| 0.001 | 1.05 | 1.03 | 1.01 |

The low value at ε = 0.1, N = 10 is the Δt/ε = 1 regime that E3 and
the M1 requirement single out. Forward and backward Euler give nearly
the same endpoint error where both are stable (ε = 1, N = 100:
6.97e-4 and 6.93e-4), which is why M1 adds Heun–Euler 2(1). S7.4 and
I1.5 repeat these checks independently.

## 5. Cost

Two levels:

1. **Deterministic work:** raw counts of right-hand sides, Jacobians,
   linear and nonlinear solves and iterations, unknowns × steps,
   transferred bytes. Selection uses non-negative weights fixed **in
   advance**, keeps the raw counts and the calibration source, and never
   adjusts weights after the fact to show an advantage.
2. **Measured cost:** wall time of the whole request, host and device
   memory, and the time of initialisation, selection, trials, error
   estimation, retries, transfers, preview and assessment, with the
   dispersion of repeated measurements.

- M1–M2 rank on work and measure real cost alongside. M3–M4 rank on
  measured or calibrated time where two candidates differ by more than
  the dispersion of repeated measurements.
- The estimator's cost counts and influences selection: global step
  doubling costs about three times the coarse work.
- Exhaustive comparison runs and exact-solution checks of a benchmark are
  recorded separately and never charged to a user request.
- No method switch is forced. No speed-up is claimed from
  indistinguishable timings.
