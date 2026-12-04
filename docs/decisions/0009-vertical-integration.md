# 0009. Integrate the strategy loop before expanding the kernels

| | |
|---|---|
| Status | Accepted |
| Date | 2026-12-04 |
| Unit | S0.1 |
| Supersedes | none |

## Context and problem

At base `4205386`, PLAN sections 7–8 put the tracer at M2, after the
foundation inference round trip. PHASE1_OUTLINE allocates 57.5 unit-days
in nine weeks. S5.1 admits one scale and one target. S5.2 lists
positivity among conserved quantities. S5.3 permits a success status
without a per-target assessment. Those interfaces cannot decide whether
a strategy is admissible and achieved every target within the budget.

## Options

| Option | Benefit | Cost |
|---|---|---|
| Complete horizontal layers, then exercise the tracer | Early provider breadth | Interface mistakes first appear after substantial numerical work |
| Integrate a real two-strategy solve at M1 | Early test of selection, assessment and total cost | Defer sparse infrastructure and inference until consumed |
| Mock the solver and predict outcomes | Cheap orchestration prototype | Cannot test numerical credibility or measure the cost of a feasible choice |

## Decision and rationale

Adopt the M1 experiment in the Phase 1 outline and the sequence in PLAN.
Keep the four targets and existing application scope. Define the execution
contract before storage APIs. Compose transport, collision and steppers
around model-specific states. Attach mathematical guarantees to a named
composition, regime and scale path. Fix the data exchanged between the
layers first. Let shared C++ interfaces emerge from real solvers.

Propose typed per-QoI targets, property evidence and whole-run accounting
in S5.1–S5.3. ADR 0005 will version the schemas after example review.
Select methods and configurations with rules. Learning may rank options
only after held-out evaluation and remains subject to realised assessment.

## Consequences and risks

CPU selection precedes full CUDA solver coverage. M0 CUDA CI, M1 upper-layer operator, transfer
and reduction parity, and M2 numerical parity expose backend problems at
successive gates. Exact smooth transport alone gives limited evidence
for stiff or intermediate scales. S7 specifies independent cases and
scale paths for those claims. The lead can cut second-domain packages
and the learning experiment under the existing cut order.

## Verification

Trace a two-scale, two-target problem through the three S5 fixture sets.
At M1 assess the exact cosine moment and record both feasible and
unsuccessful requests. At M2 compare explicit, IMEX and AP strategies against the independent
kinetic reference in S7.1 and inspect intermediate and limiting errors.
At M4 and H1 compare policy costs and false success on identical inputs
with independent references. PLAN sections 8, 10 and 11 own the gates.
