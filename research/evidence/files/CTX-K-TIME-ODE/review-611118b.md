SUBJECT: d0eda8fa706d7a8be14630a574eb3726a8bb3c48dc76533db4d1800e27ed7661

Reviewer: codex (codex exec --sandbox read-only, reasoning effort high; it wrote none of the node). Local paths are shortened to <repo> and <home>.

**Blocking findings**

1. `kernels/time/include/imce/kernels/time/integrate.h:384–387,414` — Rounded landing can undo a rejected step’s reduction indefinitely. For `t0=2^52`, `t1=t0+2`, `u'=u`, `u0=1`, initial step 2 and tolerance 1.5, the indicator is 2. The proposed step ≈1.559 rounds the endpoint to `t1`, restoring step 2 on every retry. Two unit steps would succeed. Ensure retries make progress to an interior representable time and add this regression.

2. `integrate.h:162`, `step.h:404–405` — Uniform integration still validates the unused `t0+step`. With `t0=0x1.8p971`, `t1=DBL_MAX`, `N=1`, the finite span rounds so that this sum overflows. A zero RHS is incorrectly refused. Validate the actual stage endpoint and add a regression.

3. `step.h:26–30,65–85`, `kernels/time/tests/step_test.cc:351–367` — Finding 6 remains open. `noexcept` invokes `std::terminate`, whose global handler is replaceable, contrary to CODING_STANDARD §3.8 and foundation’s single `AssertionFailure` path. Require nonthrowing callbacks through the concepts or handle exceptions explicitly. Test the chosen contract.

4. `step_test.cc:557–561,606–627` — Finding 9 remains open. Neither workspace-backed levels matrix is checked after refusal. The `u`-inside-levels case skips the entire matrix comparison, losing even the previous `(3,1)` assertion. Snapshot and compare every supplied matrix after initializing `u`.

5. `kernels/time/tests/control_test.cc:201–219,349–363,414–426` — A3 claims complete work agreement and unchanged refusal outputs. Replay omits all seven algebra counters, and refusals inspect only selected report and work fields. Compare every field and independently count callbacks on invalid controls.

**Non-blocking**

Findings 1, 2, 4, 5, 7 and 8 are otherwise addressed. Both reported landing regressions are covered. A4’s hashes match. Scope and layer dependencies are consistent. The compiler/configuration matrix remains unverified here. No builds or tests were run.

VERDICT: return
