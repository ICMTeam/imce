SUBJECT: 7e46fcf40a7b850bff5e347f916027079f745f65c4fad521f4185236564daa27

Reviewer: codex (codex exec --sandbox read-only, reasoning effort high; it wrote none of the node). Local paths are shortened to <repo> and <home>.

**Blocking findings**

1. **A2 — Admission rounds the budget upward.** `engine/run/src/run.cc:215,416–420,830` admits a 90,000 ns request against an 89,999.5 ns budget. Even integer budgets can fail through floating-point conversion. At 85 ns per step, 7,649 ns converts back to 7,649.000000000001 ns and admits a 7,650 ns run. Compare predicted completion against the original budget consistently with `Assess()` and test both boundaries.

2. **A2 — Retry ignores exhausted memory.** `engine/run/src/run.cc:464,471–473,806–813` assesses the first attempt with zero peak memory. With `RetryCase` and a one-byte memory cap, both retry solves run despite the exhausted budget. Measure peak memory before the first assessment and test that this case prevents retry.

3. **Binding rule 3 — Budget coverage was weakened.** `engine/run/tests/charges_test.cc:287–343` and `retry_test.cc:265–314` replace the ticking-clock budget sweep with zero-cost events. Removing the retry admission recheck or reverting final-cost assessment would escape these fixtures. Retain independent ticking-clock cases alongside WorkClock, including 5.5 ticks for final assessment and 10 ticks for scheduling overhead. Explicitly permit controlled test-clock advancement in `run.h:81`.

4. **R11 — Observation-time isolation is untested.** `engine/run/tests/charges_test.cc:386–425` uses endpoint-only `RetryCase`. `run.cc:308–313` therefore ignores observation times entirely. Reading caller-owned times after callbacks would still pass. Exercise a sampled target and compare samples, estimates and observation work.

5. **A1 — Joint and binding checks remain weaker than claimed.** `engine/run/tests/charges_test.cc:180–197,332–339` never checks joint event step counts and derives expected binding work from emitted steps. Incorrect step metadata can pass. Specify the expected solve sequences independently and use them for both event and charge assertions.

**Non-blocking**

The final-cost reading, predictive rechecks, full counter accumulation, cancellation ordering, scheduling distinction, input snapshots, independent retry estimates and retrying interface check are implemented. Finding 4 is resolved. Scope and layering are sound. A partial solver-failure regression would strengthen the counter coverage.

Read-only review of `7c7bb3f`. No configuration, build or tests run. Round-two evidence remains pending.

VERDICT: return
