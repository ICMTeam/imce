SUBJECT: 5f1dd0fd389d3b4d211ffb6309da7465511beff92e401ffa21dd308425b94993

Reviewer: codex (codex exec --sandbox read-only, reasoning effort medium; it wrote none of the node). Local paths are shortened to <repo> and <home>.

## Findings ledger

| Previous finding | State | Assessment |
|---|---|---|
| 1. False convergence for bounds | Fixed | The displacement calculation and small-gradient regression remain intact. |
| 2. Equality-constrained lower limit | Fixed | The outer re-evaluation checks the objective before updating multipliers. Both distinguishing fixtures remain intact. |
| 3. Report consistency | Fixed | The acceptance-order fixes remain intact. Two additional assertions check the restored objective. |
| 4. Bounds overlap | Fixed | The overlap refusals and corrected bound ordering remain intact. |
| 5. Scalar refusals | Fixed | The nine added cases and Table R remain intact. |
| 6. Relative convergence | Fixed | Earlier iterates are checked, and the bounds fixture distinguishes projected from ordinary gradient norms. |
| 7. Options copy | Fixed | The valid one-element fixture remains intact. |
| 8. Skipped curvature count | Fixed | The exact skipped-update assertion remains intact. |
| 9. Trust-region radius | Fixed | The distinguishing radius regressions remain intact. |
| 10. Exponential-fit bound | Fixed | Both independently evaluated Euclidean norms remain intact. |
| 11. Callback failures | Fixed | Table C and the distinguishing objective assertions remain intact. |
| 12. Nelder–Mead nonfinite values | Fixed | The distinguishing nonfinite fixtures remain intact. |
| 13. Minimiser assertions | Fixed | The signed Newton solution and revised box tolerance remain intact. |
| N1. SQP merit slope | Fixed | The corrected documentation remains intact. |
| N2. LM damping ceiling | Fixed | The corrected documentation remains intact. |
| N3. Full SQP Armijo check | Open, non-blocking | The claim promises merit nonincrease only. |
| New 1. Least-squares objective limit | Fixed | Both initial and trial checks and their positive-limit regressions remain intact. |
| Report-member views | Open, non-blocking | The two-element views remain. |
| Initial constraint diagnostic | Open, non-blocking | Initial Jacobian failure still leaves the available violation unpublished. |
| New 2. Bounds stopping iteration | Fixed | The claim and test comment correctly identify immediate convergence under the alternative threshold. |
| New 3. Bounds finite-value check | Fixed | `Measure` propagates nonfinite values, and the test explicitly checks finiteness at the returned and earlier iterates. |
| New 4. Objective scale | Fixed | The centred quadratic has constrained minimum zero and preserves the gradient distinction. |
| Restored report objective | Fixed | Both augmented re-evaluation failure fixtures independently evaluate the previous outer iterate's objective. |

## Blocking findings

None. The incremental changes resolve all three outstanding blocking findings without weakening the existing assertions.

## Verification of the corrections

**Bounds stopping iteration.** `research/claims/CLM-OPTIMIZE-METHODS.yaml:84–87` and `kernels/optimize/tests/bound_constrained_test.cc:246–294` now agree with the stopping order in `bound_constrained.h:333–341` and `optimize.h:780–790`.

The projected threshold is \(0.001(0.5)=0.0005\). The alternative threshold is \(0.001(999)=0.999\), which already exceeds the initial projected measure of \(0.5\). The alternative would therefore terminate before taking a step. The regression retains the exact threshold, two-iteration count and complete first-iterate checks.

**Finite-value handling.** `kernels/optimize/tests/bound_constrained_test.cc:172–193,274–286` rejects nonfinite coordinates, gradient entries and displacements before maximum accumulation can conceal them. The previous counterexample \(x=(1,\mathrm{NaN})\) now fails the explicit finiteness assertion.

**Objective scale.** `kernels/optimize/tests/bound_constrained_test.cc:37–72,246–265` uses \(c=(1,0.5)\) and retains \(b=(1000,0.5)\). Substituting these into `BoxQuadratic::Value` gives

\[
f(x)=\tfrac12\|x-c\|_2^2-999(x_1-1).
\]

Both terms are nonnegative on the box, and both vanish at \(c\). Thus \(f^*=0\), while the initial gradient remains \((-999,-0.5)\). The independent first-step derivation remains valid.

**Restored objective.** `kernels/optimize/tests/equality_constrained_test.cc:538–540,600–602` evaluates `Circle().f(prefix.x)` independently of the optimizer's reported objective. This strengthens both the lower-limit and nonfinite-constraint restoration regressions.

## Non-blocking findings

- `kernels/optimize/tests/equality_constrained_test.cc:259–289` checks SQP merit nonincrease, consistent with the bounded claim. Full Armijo verification remains optional.
- `kernels/optimize/tests/refusals_test.cc:193,549,556` retains two-element views beginning at a scalar report member. The current overlap checks return before indexing their second element.
- `kernels/optimize/include/imce/kernels/optimize/equality_constrained.h:390–397` preserves the known initial objective on Jacobian failure. Publishing the available constraint violation would improve diagnostics.

No new non-blocking finding arose from this diff.

## Scope and evidence

I reviewed the committed diff `d9a11e79067f..54f15a56972a`, both commit messages, the generated brief, acceptance item A1, the revised claim, relevant implementation and test paths, and the research records. The generated subject matches the requested digest.

The changes are confined to `kernels/optimize` and the node's research records. The recorded SHA-256 of EVD-OPTIMIZE-REVIEW-3 matches its committed report. The diff introduces no production-code changes, dependency changes, layer violations or engine-invariant violations. A1 retains test coverage across all named method families.

The claim remains proposed with an empty evidence list. Passing test, review and integration evidence remain outstanding before gluing. The reported compiler, formatting, remote test and mutation results cannot be independently confirmed from the committed records. I did not build the project or run tests.

VERDICT: accept
