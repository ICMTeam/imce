SUBJECT: 1a31998bb4555812aedf3d836cfcee957ffcf2a48327c4b4a4a5c5969334205f

Reviewer: codex (codex exec --sandbox read-only, reasoning effort high; it wrote none of the node). Local paths are shortened to <repo> and <home>.

**Blocking findings**

1. `kernels/time/include/imce/kernels/time/step.h:67–87,458,497,540,552` — The concepts check an rvalue `double`, but every callback receives an lvalue time. An overloaded callback with a `noexcept` `double&&` overload and a throwing `double&` overload passes the concept and can terminate execution. Check the actual invocation types or pass time by value as a prvalue. Add overloaded-callback regressions.

2. `integrate.h:232–233,369,427` — The shorter-retry guarantee remains false. With valid `min_factor=1`, the reported `2^52` regression repeats the rejected step of 2 until exhaustion. Floating-point rounding can also preserve a rejected step. Require strict reduction or report numerical failure when reduction is impossible. Test both cases.

3. `integrate.h:395–406` — Interior rounding can advance time farther than the computed state. For `u'=1`, `u₀=0`, `t₀=2^52`, `t₁=t₀+2`, initial step `0.75`, the first time advances by 1 while the state advances by 0.75. The integration succeeds with 1.75 instead of 2. Reconcile elapsed time and the integration step while preserving stability and retry reduction. Add a constant-RHS regression.

4. `kernels/time/tests/control_test.cc:338–350`, `research/claims/CLM-TIME-CONTROL.yaml:17–19` — The `2^53+2` landing case never invokes the replay despite the new claim of replay agreement. Add `ExpectSame` for this case or narrow the claim.

5. `kernels/time/tests/stability_test.cc:188–194` — A2 claims no work charged for unstable explicit integrations, but checks only three counters. Check all counters, including rejected steps, Jacobian evaluations and algebra work.

**Non-blocking**

Review 2 findings 2, 4 and 5 are addressed. The original rounded-retry regression is covered. A1’s frozen references, A4’s hashes, scope and layer dependencies are consistent. The compiler/configuration matrix remains unverified here. No builds or tests were run.

VERDICT: return
