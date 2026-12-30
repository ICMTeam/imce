SUBJECT: 5f856dc73c8aeb5eead434acbf41d4aa53b26ad74b66b5b9e12ae322eb229bd3

Reviewer: codex (codex exec --sandbox read-only, reasoning effort medium; it wrote none of the node). Local paths are shortened to <repo> and <home>.

## Findings ledger

| Previous finding | State | Assessment |
|---|---|---|
| 1. False convergence for bounds | Fixed | Directly clipping the displacement preserves the small gradient. The regression checks its exact measure and subsequent step. |
| 2. Equality-constrained lower limit | Open | The original counterexamples are fixed. The outer re-evaluation and an important distinction in the regression remain uncovered. |
| 3. Report consistency | Fixed | SQP and least squares defer acceptance until the Jacobian succeeds. The equality initialisation preserves the available objective. |
| 4. Bounds overlap | Fixed | Lower/upper overlap is refused. The lower-over-report case now has valid bound ordering. |
| 5. Scalar refusals | Open | Several independent refusal cases remain absent. |
| 6. Relative convergence | Open | Positive tests exist, but the bounds fixture cannot distinguish the projected initial measure from the ordinary gradient norm. The first-iterate assertion is also incomplete. |
| 7. Options copy | Fixed | The one-element view uses valid storage and changes a field needed by subsequent searches. |
| 8. Skipped curvature count | Fixed | The hand-derived solve checks exactly one skipped update. |
| 9. Trust-region radius | Fixed | The subsequent accepted point distinguishes retention, and the interior rejection distinguishes step length from radius. |
| 10. Exponential-fit bound | Fixed | Both Euclidean norms are evaluated independently using the measured gradient. |
| 11. Callback failures | Open | The prefix selection and complete Status comparison are improved. Equality objective and SQP Hessian failures remain untested, and some available objectives escape comparison. |
| 12. Nelder–Mead nonfinite values | Fixed | The negative-infinity trial and NaN simplex vertex distinguish the required conversion. |
| 13. Minimiser assertions | Fixed | Newton checks the signed solution. The revised box claim matches the existing coordinate tolerance. |
| N1. SQP merit slope | Fixed | The documentation acknowledges zero slope. |
| N2. LM damping ceiling | Fixed | The documentation specifies when the ceiling is checked. |
| N3. Full SQP Armijo check | Open, non-blocking | The claim still promises merit nonincrease only. |
| New 1. Least-squares objective limit | Blocking | The expanded objective-limit claim includes valid positive limits that both least-squares methods ignore. |

## Blocking findings

Header locations below are relative to `kernels/optimize/include/imce/kernels/optimize/`, test locations to `kernels/optimize/tests/`, and claim lines to `research/claims/CLM-OPTIMIZE-METHODS.yaml`.

### 1. Equality objective-limit coverage remains incomplete

`equality_constrained.h:654–676`, `equality_constrained_test.cc:393–412`, claim lines 28–30 and 85–88.

The augmented solver re-evaluates the objective at the inner result but never checks that evaluation against the limit before updating the multipliers and committing the outer iteration. A callback returning a finite below-limit value on that re-evaluation can therefore produce an accepted below-limit iterate. The adjacent nonfinite regression already treats this re-evaluation as a distinct failure site.

The new inner-trial regression also uses \(f=-x,\ c=y\) with \(y=\lambda=0\) throughout. Consequently \(L_A=f\) at every trial. A regression that mistakenly checks the augmented objective on trials while correctly checking the original objective at initialisation can pass.

Use \(f=-x,\ c=x,\ x_0=\lambda_0=0,\ \mu=10\) and limit \(-0.5\). The first unit trial has \(f=-1\) and \(L_A=4\). It must terminate immediately with `kUnboundedBelow`, preserving the initial outer state. Add this distinguishing case and check the lower limit on the outer re-evaluation before modifying either multiplier or report.

### 2. Independent scalar refusal cases are still missing

`refusals_test.cc:390–497`, `least_squares.h:145–158`, `nelder_mead.h:114–135`, claim lines 37–41 and 99–101.

Examples of uncovered refusals include:

- Least-squares `acceptance = kTiny`. The existing negative, NaN and upper-bound cases cannot detect acceptance of a positive subdomain value.
- Nelder–Mead `value_tolerance = -1`. Its only direct refusal case is NaN. Replacing its tolerance check with a domain-only check would admit negative tolerances while retaining that refusal.
- Nelder–Mead `value_tolerance = kTiny` and `kHuge`, `point_tolerance = kTiny`, and `zero_step = kHuge`.
- Positive above-domain equality `constraint_tolerance` values, and positive below-domain SQP `constraint_tolerance`.

For example, accepting a finite negative Nelder–Mead value tolerance makes its convergence criterion impossible to satisfy. No committed refusal case catches that change.

Add isolated edits through the existing fresh-fixture machinery for the missing independently exercisable conditions. Retain the callback-count and bitwise state comparisons.

### 3. The relative-tolerance tests do not establish the full revised claim

`bound_constrained_test.cc:237–260`, `unconstrained_test.cc:337–364`, `newton_optimize_test.cc:438–461`, `least_squares_test.cc:422–443`, `equality_constrained_test.cc:415–448`, claim lines 88–91.

At the bounds test's initial point \((-2,-2)\), the gradient is \((-11,-10)\). The projected displacement is \((11,2.5)\). Both maximum norms are **11**. Using the unprojected initial gradient to set the relative threshold therefore produces exactly the expected threshold.

The same quadratic from \((0,-2)\) has gradient \((-3,-8)\) and projected displacement \((3,2.5)\). Its required initial measure is 3, while the ordinary gradient norm is 8. Use such a distinguishing fixture.

Additionally, checking the final iterate and its immediate predecessor establishes only that the predecessor fails the criterion. Optimality measures need not decrease monotonically. A trajectory with measures \(10,0.5,2,0.25\) and threshold 1 passes that comparison despite missing the first qualifying iterate.

Check every earlier accepted iterate against the independently evaluated criterion, including feasibility for equality constraints, or narrow the claim to the adjacent-iterate comparison actually performed.

### 4. Equality callback coverage and objective assertions fall short of the revised claim

`equality_constrained_test.cc:78–88,148–154,295–350`, `least_squares_test.cc:404–416`, `nelder_mead_test.cc:352–367`, claim lines 91–97.

The equality objective and SQP Lagrangian Hessian callbacks always return success. The failure loop switches exclusively between constraints and their Jacobian. A defect translating the SQP Hessian's failed Status or losing the augmented solver's outer state on an objective failure would escape the entire suite. Newton's Hessian test exercises a different callback and implementation path.

Add first, middle and last failures for both equality objectives and the SQP Hessian, using the new independent prefix selection and complete Status comparison.

There are also two concrete omissions in the objective assertions:

- A least-squares Jacobian failure on its first call gives `j < 0`, although the initial residual has already provided \(f(x_0)\).
- Nelder–Mead failure on call 3 also gives `j < 0`, although the first simplex vertex has already provided \(f(x_0)\).

In both cases replacing the available reported objective with NaN escapes the new assertion. Check the objective whenever its evaluation succeeded, independently of whether a complete iteration or simplex exists. Qualify the claim for failures before the first successful objective evaluation, when the documented result is NaN.

### 5. The expanded objective-limit claim is false for least squares

`least_squares.h:15–17,338–344,509–522,552–577`, `optimize.h:54–58,548–553`, claim lines 26–30.

Both least-squares methods ignore `objective_lower_limit` because their objectives are nonnegative. However, the shared criteria accept positive limits.

Take \(r(x)=x,\ J=1,\ x_0=0\), with `objective_lower_limit = 1`. The valid finite objective is zero, strictly below the limit. Both methods return `kConverged` instead of the claimed `kUnboundedBelow`.

A trial case is \(x_0=2\) with the same residual and limit. Gauss–Newton's first trial reaches zero and should leave the previously accepted point at 2.

Apply the lower-limit check to the initial and trial residual objectives for both methods, with independent regressions, or explicitly exclude least squares from the shared lower-limit promise and reconcile the common documentation.

## Non-blocking findings

- `equality_constrained_test.cc:245–275` continues to establish merit nonincrease. The stronger SQP Armijo inequality remains untested, consistent with the narrower claim.
- `refusals_test.cc:193,531,538` still constructs two-element views beginning at a scalar report member. The current overlap checks return before indexing the second element. One-element fixtures would avoid relying on adjacent scalar storage if those checks regress.
- `equality_constrained.h:391–396` preserves the known initial objective on Jacobian failure, but leaves the already available constraint violation unset. Publishing it would improve diagnostic consistency.

## Scope and evidence

The incremental diff is confined to the declared module and its research records. The previous failed review's recorded digest matches its committed report. I found no new layer or engine-invariant violation.

The claim remains proposed with no passing test or integration evidence recorded. The stated compiler, formatting and mutation checks cannot be independently confirmed from these records. I reviewed the committed diff, messages, brief, code and tests without building or running tests.

VERDICT: return
