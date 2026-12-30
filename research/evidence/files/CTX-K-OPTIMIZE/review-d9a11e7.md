SUBJECT: f3b722c771975bf3e4258496f22270e6d14f5e1a97f78ee3fa34b541faeea9b9

Reviewer: codex (codex exec --sandbox read-only, reasoning effort medium; it wrote none of the node). Local paths are shortened to <repo> and <home>.

## Findings ledger

| Previous finding | State | Assessment |
|---|---|---|
| 1. False convergence for bounds | Fixed | The displacement calculation and small-gradient regression remain intact. |
| 2. Equality-constrained lower limit | Fixed | The outer re-evaluation now checks the limit before updating multipliers. The new inner-trial fixture distinguishes \(f\) from \(L_A\). |
| 3. Report consistency | Fixed | The earlier acceptance-order fixes remain intact. |
| 4. Bounds overlap | Fixed | The overlap refusals and corrected bound ordering remain intact. |
| 5. Scalar refusals | Fixed | All nine missing cases identified in the previous review were added. Table R enumerates the tested cases. |
| 6. Relative convergence | Fixed | The tests inspect every earlier iterate, and the bounds fixture distinguishes projected from ordinary gradient norms. Two new issues with that fixture are listed below. |
| 7. Options copy | Fixed | The valid one-element fixture remains intact. |
| 8. Skipped curvature count | Fixed | The exact skipped-update assertion remains intact. |
| 9. Trust-region radius | Fixed | The distinguishing radius regressions remain intact. |
| 10. Exponential-fit bound | Fixed | Both independently evaluated Euclidean norms remain intact. |
| 11. Callback failures | Fixed | Table C covers the missing equality objectives and SQP Hessian. The newly added objective assertions distinguish available values from first-call failures. |
| 12. Nelder–Mead nonfinite values | Fixed | The distinguishing nonfinite fixtures remain intact. |
| 13. Minimiser assertions | Fixed | The signed Newton solution and revised box tolerance remain intact. |
| N1. SQP merit slope | Fixed | The corrected documentation remains intact. |
| N2. LM damping ceiling | Fixed | The corrected documentation remains intact. |
| N3. Full SQP Armijo check | Open, non-blocking | The claim continues to promise merit nonincrease only. |
| New 1. Least-squares objective limit | Fixed | Both methods check initial and trial objectives. The positive-limit regressions exercise both paths. |
| Previous non-blocking report-member views | Open, non-blocking | The two-element views remain. |
| Previous non-blocking initial constraint diagnostic | Open, non-blocking | Initial Jacobian failure still leaves the available violation unpublished. |
| New 2. Bounds stopping iteration | Blocking | The revised claim gives the wrong stopping iteration for the alternative threshold. |
| New 3. Bounds finite-value check | Blocking | The new final-iterate assertion admits a NaN coordinate. |
| New 4. Objective scale | Blocking | The new bounds fixture contradicts the claim about objective minima near zero. |

## Blocking findings

### 1. The alternative bounds threshold would converge at iteration zero

`research/claims/CLM-OPTIMIZE-METHODS.yaml:84–86`, `kernels/optimize/tests/bound_constrained_test.cc:238–263`, `kernels/optimize/include/imce/kernels/optimize/bound_constrained.h:333–341`, `optimize.h:780–790`.

The revised claim says that deriving the threshold from the ordinary gradient would stop one iteration earlier. The test comment likewise predicts convergence at \(x_1\).

The fixture establishes

\[
\pi(x_0)=0.5,\qquad
\|\nabla f(x_0)\|_\infty=999,\qquad
\tau_r=0.001.
\]

Changing only the threshold calculation gives \(\theta=0.999\). Consequently \(\pi(x_0)\leq\theta\) already holds. `Finished` evaluates that condition before the first step.

The incorrect threshold therefore produces **zero iterations**, two fewer than the asserted two. The regression detects the faulty threshold, but the committed claim about its effect is false.

**Fix:** Correct the claim and test comment to say that the alternative threshold causes immediate convergence at \(x_0\). Retain the existing threshold, first-step and iteration-count assertions.

### 2. The bounds relative-convergence assertion accepts a nonfinite solution

`kernels/optimize/tests/bound_constrained_test.cc:174–184,260–265`, `research/claims/CLM-OPTIMIZE-METHODS.yaml:37–38,80–86`.

The final iterate is checked using `Measure`, which accumulates its result with `std::max`. A NaN displacement can disappear from that accumulation.

For example, consider a regression returning \(x=(1,\mathrm{NaN})\) on the successful two-iteration solve while leaving the limited runs unchanged. `BoxQuadratic::Gradient` propagates the NaN through its arithmetic, including multiplication by zero. The displacement comparisons produce NaNs, and `std::max(0.0, NaN)` retains zero.

The resulting assertions pass:

- The computed measure is zero and satisfies the threshold.
- The first coordinate is exactly one.
- The earlier limited runs still meet their assertions.

The test therefore does not establish that the returned iterate meets the claimed criterion. This counterexample uses the committed, finite, in-domain inputs and requires no intermediate overflow or underflow.

**Fix:** Reject nonfinite coordinates and gradient entries before evaluating the projected measure. Make `Measure` propagate a nonfinite displacement explicitly, as the shared `MaxDifference` helper does. Assert finiteness of the independently evaluated measure before comparing it with the threshold.

### 3. The new bounds fixture contradicts the objective-scale claim

`research/claims/CLM-OPTIMIZE-METHODS.yaml:31–34`, `kernels/optimize/tests/bound_constrained_test.cc:37–72,238–251`.

The claim states that the tests use problems with \(f^*\) near zero. The new relative-tolerance fixture uses the unshifted objective

\[
f(x)=\tfrac12\left((x_1-1000)^2+(x_2-0.5)^2\right)
\]

on \([0,1]^2\). Its constrained minimiser is \((1,0.5)\), giving

\[
f^*=\tfrac12(999)^2=499000.5.
\]

`BoxQuadratic::Value` evaluates precisely this unshifted objective for the supplied `a`, `b` and `c`. The large constant is present in every evaluation.

**Fix:** Set the fixture's centring point `c` to `{1.0, 0.5}` while retaining `b = {1000.0, 0.5}` and the identity matrix. This preserves the gradient and projected-gradient distinction while shifting the constrained minimum to zero. Alternatively, qualify the objective-scale sentence to describe the tests to which it actually applies.

## Non-blocking findings

- `kernels/optimize/tests/equality_constrained_test.cc:259–289` checks SQP merit nonincrease. This matches the bounded claim. Full Armijo verification remains an optional improvement.
- `kernels/optimize/tests/refusals_test.cc:193,549,556` retains the two-element views beginning at a scalar report member. The current overlap checks return before indexing their second element.
- `kernels/optimize/include/imce/kernels/optimize/equality_constrained.h:390–397` preserves the known initial objective on Jacobian failure. Publishing the available constraint violation would improve diagnostics.
- `kernels/optimize/tests/equality_constrained_test.cc:515–539` would benefit from comparing the restored report objective with the previous outer iterate's independently evaluated objective, alongside the existing state and iteration-count comparisons.

## Scope and evidence

I reviewed the committed incremental diff and both commit messages from `0ac41c292dde` through `d9a11e79067f`, the generated brief, A1, the revised claim, implementation paths, tests and research records.

The changes are confined to `kernels/optimize` and the node's research records. The previous failed review's recorded SHA-256 matches its committed report. I found no new layer or engine-invariant violation.

The claim remains proposed with an empty evidence list. The brief reports outstanding passing test, review and integration evidence. The reported compiler, formatting, remote test and mutation results cannot be independently confirmed from the committed records. I did not build the project or run tests.

VERDICT: return
