SUBJECT: 375d80900cf41966d877fc6aee536bb14909e9681b9beb50045d5ffd821abb60

Reviewer: codex (codex exec --sandbox read-only, reasoning effort medium; it wrote none of the node). Local paths are shortened to <repo> and <home>.

## Findings ledger

| # | Previous finding | State | Assessment |
|---|---|---|---|
| 1 | Forcing bounds | Fixed | Both forcing parameters enforce the lower bound. |
| 2 | Options aliasing | Fixed | All three vector solvers snapshot their options before iteration. |
| 3 | Preconditioner failure classification | Fixed | Both sides and both error codes retain the callback failure classification. |
| 4 | Trust-radius equality | Fixed | A full Newton step of length exactly Δ qualifies as a boundary step. |
| 5 | Anderson finite termination | Fixed | The header qualifies GMRES equivalence by full, untruncated, full-rank history and non-stagnation. The iteration bound is confined to the demonstrated map. |
| 6 | Krylov work accounting | Fixed | The wrappers count applications before invoking callbacks. Failure regressions compare reported counts with independent callback counters and check attempted solves. |
| 7 | Forcing-term coverage | Fixed | The independently evaluated residual inequality remains checked at every recorded step. |
| 8 | Accuracy references | Fixed | The analytic Jacobian reference and long-double Euclidean error calculation remain intact. |
| 9 | Scale outcome agreement | Fixed | The scale regressions retain outcome comparisons. |
| 10 | Refusal callback observation | Fixed | Counting preconditioners still establish zero applications on refusal. |
| 11 | Final bracket | Fixed | The test requires ordered endpoints and independently evaluates both endpoint residual magnitudes, allowing ties. |
| 12 | Scaling function values | Fixed | Both interval-only and simultaneous interval and function-value scaling remain covered. |
| 13 | Trust-radius cap | Fixed | The claim now states the implemented update, min(2Δ, 2^500). |
| 14 | Exact lower-bound steps | Fixed | Both forcing modes record all 21 residual evaluation points and compare each exactly against independently derived 2^-k. |

## New findings

No new blocking defects found in `717af3922cd3..9c264ac24a5e`.

## Non-blocking observations

- `kernels/algebra/nonlinear/include/imce/kernels/algebra/fixed_point.h:27–29` could describe the rank test more precisely. A deficient QR diagonal triggers removal of the **oldest** column, which can differ from the column that triggered the test. The preceding algorithm description and YAML claim already state the correct rule, consistent with lines 177–181.
- The additional Krylov method enumerators remain exercised at an initial root in `tests/refusals_test.cc:457–464`. Nontrivial forwarding cases would improve coverage.

## Review scope and evidence

The incremental changes strengthen the A1 and A2 regressions without weakening existing assertions. The new expected values come from callback observations, analytic expressions and independent endpoint evaluations.

Both commits respect output ownership and introduce no upward layer dependency, device-code addition or engine-invariant violation. The previous failed review is retained, and its report SHA-256 matches `EVD-NONLINEAR-REVIEW-2`.

The generated brief matches the requested HEAD and review subject. Both claims remain proposed, with passing test and integration evidence outstanding before gluing. This was an independent static review. I did not build the project or run CTest.

VERDICT: accept
