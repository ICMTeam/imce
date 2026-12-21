SUBJECT: 6d018cdf06a906cd1c0226bdc0f2e301c3c64c8876bb6d8a117765cd6e04f74e

Reviewer: codex (codex exec --sandbox read-only, reasoning effort high; it wrote none of the node). Local paths are shortened to <repo> and <home>.

**Blocking findings**

1. `imex.h:675,731,837–840` — Both methods reconstruct the endpoint as `t + dt`. With `t0 = -1`, `t1 = 2^-54` and one step, the last source evaluation occurs at zero, violating CLM-SEMIDISCRETE-ORDERS. Pass `next` directly to both steppers and test this rounding case. Also reject schedules containing zero-length steps, such as three steps from `2^52` to `2^52 + 2`.

2. `imex.h:451–456,536–539` — Squaring residual components can underflow. For Euler with scalar `A = 0`, `u₀ = 0`, `g = 1e-200`, `dt = 1` and CG tolerance `1e-250`, the initial residual is recorded as zero and the incorrect unchanged state succeeds. This violates A2. Use scaled norm and CG arithmetic, or report numerical failure when the iteration cannot represent its intermediates. Add a regression.

3. `imex.h:366–367` — Rounded addition can admit indefinite matrices. Diagonal `(2^54, 2^54, 1)` and off-diagonal `(-2^54, -1)` pass, although the all-ones vector has quadratic form `-1`. The contraction proof therefore does not cover every accepted matrix. Enforce the mathematical hypothesis with rounding-aware validation and compatible assembly.

4. `imex.h:45–50`, `CLM-SEMIDISCRETE-ALGEBRA.yaml:13–15` — The perturbation statement needs identical methods and time grids and a 1-Lipschitz target. Exact Euler and ARS integrations of `u′ = -u` already differ with zero solve residuals. Moreover, `Q(x) = x sin(πx)` satisfies `|Q(x)| ≤ |x|` but can amplify differences. State the necessary hypotheses explicitly.

5. `imex_test.cc:305,355,368–375`, `c_algebra_test.cc:91,106–112` — Expected orders and stage counts use production traits, and neither residual test independently verifies the recorded norms. Suppressing `residual_max` for systems larger than three unknowns escapes these checks. Use independent method constants and hand-computable residual cases checking both aggregates, including multiple stages.

6. `imex_test.cc:540–571` — The shared-memory refusals do not check callback counts or state preservation in the first two cases. The overlapping diagonal case also supplies an independently invalid matrix. Use otherwise valid matrices, counting callbacks and snapshots for each refusal.

7. `semidiscrete_test.cc:152,193` — Both checks use relative tolerances where CLM-SEMIDISCRETE-ORDERS states absolute bounds. An average near 2 with error `1.5e-13` passes. Enforce the stated absolute tolerances or explicitly qualify the claim as relative.

**Non-blocking:** The ARS tableau, eigenvalue factors under their proper hypotheses, spatial discretization, benchmark C refinement bands, reference sampling, layer dependencies and changed-path scope are consistent. Clarify that CG fails when its iteration allowance is exhausted without convergence. The four-configuration evidence remains pending. Review was read-only, with no build, configuration or test execution.

VERDICT: return
