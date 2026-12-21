SUBJECT: 15fd09dcb2cdf164e6be8875907fd079949d85827d486ecbc0c26e88df3ffc0c

Reviewer: codex (codex exec --sandbox read-only, reasoning effort high; it wrote none of the node). Local paths are shortened to <repo> and <home>.

**Blocking findings**

1. `imex.h:603–615,638` — CG can loop forever. For Euler with `A = 0`, `u₀ = (0,0)`, `g = (3,3)`, `dt = 1` and tolerance `sqrt(18)`, the scaled norm is `4.242640687119286`, while `sqrt(rr)` is `4.242640687119285`. The inner loop skips every iteration, leaving the outer loop unchanged. Require at least one iteration per restart, subject to the iteration limit, and add this regression.

2. `CLM-SEMIDISCRETE-ALGEBRA.yaml:10–12`, `imex.h:631–636` — The non-normal `r·r` failure claim exceeds the implementation. For Euler with `A = diag(0,1)`, zero initial state, `g = (1,2^-512)`, `dt = 1` and tolerance `2^-520`, the first iteration produces `rr = 2^-1024`, and the second converges successfully. Restrict the claim to starts and restarts, or enforce it throughout unconverged iterations.

3. `imex_test.cc:278` — The hand-computed maximum permits `4e-14` relative error because the tolerance omits `kDt = 0.25`. A `2e-14` relative error passes despite the claimed `1e-14`. Use `kStepTolerance * kDt * norm`. Also include a case with more than three unknowns and an earlier maximum to catch the previous suppression example and recording only the last residual.

4. `imex_test.cc:620–637` — Shared-memory refusals still supply `NoExplicitTerm` exclusively. Calling `E` before rejecting an overlap would escape these checks despite the claim that neither callback runs. Exercise each refusal with a counting explicit callback too.

**Review 1 disposition:** Findings 1, 3, 4 and 7 are resolved. Finding 2's original underflow case is fixed, with the CG defects above remaining. Findings 5 and 6 are partially resolved. Changed-path scope and layer rules hold. Four-configuration evidence remains pending. Review was read-only, without configuration, compilation or test execution.

VERDICT: return
