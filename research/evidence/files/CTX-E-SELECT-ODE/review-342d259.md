SUBJECT: d2ba16aded97ae201dfc115c9edf7e75d75de416773ec0e52f2808866375a31f

Reviewer: codex (codex exec --sandbox read-only, reasoning effort high; it wrote none of the node). Local paths are shortened to <repo> and <home>.

**Blocking findings**

1. **CLM-SELECT-WEIGHTS overstates coverage.** `trials_test.cc:175–180`, `research/claims/CLM-SELECT-WEIGHTS.yaml:21–24`. Work comparisons skip refused solves. Forward Euler at ε = 0.01, N = 10 predicts 10 RHS evaluations but `Solve()` refuses it and charges zero. Restrict the equality claim to accepted solves and independently check the expected 304 accepted and 32 refused calls, including zero work on refusal.

2. **The work oracle uses production code.** `trials_test.cc:200`, `rule_test.cc:138–140`. Both selection and the exhaustive comparison use `WeightedWork()`. A weighting defect affecting large counts could corrupt both rankings identically. The record check also misses omitted unweighted counters, such as Newton iterations. Compute expected weighted sums independently from frozen weights and check all six candidate counters against independently accumulated counts for both solves. This violates OS binding rule 2.

3. **The tie test misses its second criterion.** `select_test.cc:315–325`. Duplicate cards have identical work at identical N. Preferring larger N in a genuine within-card tie would pass. Add a card with zero per-step work and multiple eligible step counts, then require the smallest eligible N.

**Non-blocking**

- `select.h:377–382` omits propagated `kOverflow`. Its file description also says no function accepts weights, although `WeightedWork()` does.
- `select_test.cc:139–169`, `select.cc:27`, and `fit_ode_rule.py:102–249` need named, justified tolerances, a suppression rationale and Python type hints respectively.
- Preserve the printed trial table as evidence for the reported 11/12 optimum count and three-method observation.

The freeze interpretation, feasibility definition, 2× comparison bound and benchmark-specific calibration scope are reasonable. A3 matches the estimator overlap. Scope, layers, dependencies and the production R8–R10 handling look sound. I reviewed the committed changes read-only without building or running tests.

VERDICT: return
