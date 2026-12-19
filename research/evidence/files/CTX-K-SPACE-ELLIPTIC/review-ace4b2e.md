SUBJECT: fa92930cb81e8ff0d9056b299aa0b4293cdf3314c04db78e82670bf0a0129497

Reviewer: codex (codex exec --sandbox read-only, reasoning effort high; it wrote none of the node). Local paths are shortened to <repo> and <home>.

Findings 1, 2, 4 and 6 are fixed. Two blocking issues remain.

1. `kernels/space/tests/elliptic_test.cc:289–300,309,376–390` — Expected zero counts inherit production `SpaceWork` defaults, violating independent expectations. Moving the elliptic-solve charge from `SolveElliptic` into the default initializer would leave these tests passing while charging refusals. Specify all seven expected counts explicitly, including zeros.

2. `kernels/space/include/imce/kernels/space/elliptic.h:34–36` — The derivative error is the **derivative** of the quadrature error. With one cell on [0,1], midpoint quadrature and \(f(y)=8(y-1/2)^3-3(y-1/2)^2\), the integral at \(x=3/4\) is exact, yet \(q_h'+f=1/64\). State \(q_h'=-f+E'(x)\), where \(E\) is the exact integral minus its quadrature approximation.

**Non-blocking:** Rename `reference_test.cc:244` to reflect the measured gradient and flux bounds.

Read-only review of `ace4b2e`. No builds, configuration or tests run.

VERDICT: return
