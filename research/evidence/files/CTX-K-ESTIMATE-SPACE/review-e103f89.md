SUBJECT: d03594b1b7819e3eaa83ab06ced8093dc45d06a4ea7938ab6c2a6d70e26734fc

Reviewer: codex (codex exec --sandbox read-only, reasoning effort high; it wrote none of the node). Local paths are shortened to <repo> and <home>.

**Blocking findings**

1. `tests/model_error_test.cc:182–189` — A2 claims period-split quadrature, but cuts are added only for listed jumps. For the sinusoid at ε = 1/64, the full-domain integrals use eight panels spanning eight periods each. Add every interior period boundary and cross-check the flux constant against \(1/2+\varepsilon/12\).
2. `tests/reference_test.cc:421–483` — A1 checks aggregate availability only. Swapping the available λ = 0.23 cases with λ = 0.13 cases could pass. The claimed maximum near 7, its location and algebraic dominance are also unchecked. Assert the case-specific outcomes, reasons and maximum, or narrow the claim.
3. `tests/algebraic_test.cc:220` — A1 claims a bound at least as large as the perturbation. A bound \(5\times10^{-14}\) below it passes. Assert `>= largest` or state the allowance in the claim.
4. `tests/model_error_test.cc:430–447`, `tests/reference_test.cc:632–644` — Always selecting the solution bound in `DecideCoarseTarget` would pass because synthetic bounds coincide and B has no gradient or flux estimate. Test distinct bounds with available estimates for every QoI. Also assert the claimed gradient bound above 0.21.
5. `tests/reference_test.cc:651–679` — E4 is incomplete for coarse decisions. At ε = 1/4 the mean misses tolerance 0.05 despite a true error within it. Count false failures and false successes separately across the coarse decisions.
6. `algebraic.h:202–220` — R10 loses completed residual work on numerical failure. The existing overflowing-resistance case computes one residual and records zero. Charge computed residuals before returning `kNumerical` and test that count.

**Non-blocking**

- `model_error.h:55–57` incorrectly gives whole-period flux order \(O(\varepsilon^2)\). The formula gives \(O(\varepsilon+\delta^*)\). Clarify that whole-period alignment is caller-asserted.
- `mesh_doubling.h:612,810–829` has an unnecessary final doubling that can overflow and ambiguous counter-overflow refusal semantics. Clarify and guard both.
- `tests/reference_test.cc:506` fixes the noise floor at the initial mesh throughout control. Document that distinction. Name and justify remaining literal test tolerances.

The Green’s-function argument, residual allowance and periodic bound derivation otherwise check out. Scope, layer dependencies and frozen-reference wiring are sound. No existing test was weakened. This was a read-only review of both proposed claims, with no build or test execution.

VERDICT: return
