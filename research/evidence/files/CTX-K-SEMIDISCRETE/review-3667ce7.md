SUBJECT: 9b5be8bbb60e4fbf55868e0dd6e0b2b5f8b406477f5bc0dfb033b1e42bcd2d87

Reviewer: codex (codex exec --sandbox read-only, reasoning effort high; it wrote none of the node). Local paths are shortened to <repo> and <home>.

**All four review 2 findings are resolved.**

1. `imex.h:605–641` — The bounded do-while loop prevents zero-progress restarts. The rounding regression checks one iteration and zero residual.
2. `CLM-SEMIDISCRETE-ALGEBRA.yaml:9–12` — The normal-positive `r·r` requirement now matches the start and restart checks.
3. `imex_test.cc:279,300–347` — The relative tolerance is corrected. Independent five-unknown calculations verify both aggregates and the earlier maximum for both methods.
4. `imex_test.cc:693–762` — Every overlap refusal checks both callback configurations, matching error codes, unchanged memory and zero work.

No new blocking defects, weakened tests, scope violations or layer violations found. A1 and A2 retain independent test coverage.

**Non-blocking:** Four-configuration evidence and final evidence review remain pending. This review was read-only, without configuration, compilation or test execution.

VERDICT: accept
