SUBJECT: a764262c82174399e49e37626631ddc3ab3716146b2acd315f08f89fb2b80424

Reviewer: codex (codex exec --sandbox read-only, reasoning effort high; it wrote none of the node). Local paths are shortened to <repo> and <home>.

**Blocking findings**

1. `kernels/estimate/include/imce/kernels/estimate/step_doubling.h:309–310,328–329` — Double rounding can still produce a false zero. With `d = 3 * denorm_min()`, `p = 3`, and `s = 7.0 / 6.0`, the exact estimate using the binary64 inputs exceeds half the least subnormal and rounds to `denorm_min()`. The significand product rounds to `0.4375`, yielding zero after scaling. Handle this rounding boundary, add a regression, and qualify the zero guarantee for genuine final underflow.

2. `step_doubling.h:518–520` — An overflowing difference reaches `frexp` before the finiteness check. Its unspecified exponent can cause signed overflow in the exponent addition at line 329. Return `kNonFiniteEstimate` before calling `ScaledEstimate` when the difference is non-finite.

3. `kernels/estimate/tests/reference_test.cc:715–722,765` — Both decision counts come from the estimator's availability branch, making their equality tautological. Assert independent frozen counts per request. For ε = 1, 0.1, 0.01 and 0.001 respectively, the decided/unavailable counts are 21/0, 21/0, 17/4 and 15/6.

**Non-blocking**

The request snapshot, independent differences and rounding filters, calibrated re-estimation, and failure diagnostics are fixed. Frozen data reproduce all stated statistics and the 222/30/0/2 totals. Scope and production dependencies agree. Retain the direct moved-from refusal regression, name tolerance constants, and document allocation-size overflow.

Review 1's record names commit `438888f` although its subject and note identify `2b6f11c`. Record subsequent reviews before changing the reviewed tree. Compiler-matrix evidence remains pending. No builds, configuration or tests were run.

VERDICT: return
