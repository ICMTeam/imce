SUBJECT: cba770eab30b1d0e4834b0777d7178f4d771d9379b01b27d850e397985227408

Reviewer: codex (codex exec --sandbox read-only, reasoning effort high; it wrote none of the node). Local paths are shortened to <repo> and <home>.

**Blocking findings**

1. **A1 — The binding fixture permits overruns.** `engine/run/tests/charges_test.cc:247–264` accepts a 0.5-tick budget finishing at 3 ticks. Worse, `engine/run/src/run.cc:340–362` assesses before charging assessment. A 5.5-tick budget can return `target_missed` with 6 ticks charged. Assess against the final measured cost and add a genuinely binding fixture asserting wall time within budget. The documented overshoot allowance weakens A1.

2. **A2 — Retry admission uses stale remaining time.** `engine/run/src/run.cc:674–694` admits a six-tick retry at tick 5 with an eleven-tick budget. At `attempt_started` it has only four ticks remaining. Recheck predicted cost against the remaining budget before starting retry work, including scheduling overhead. Update `retry_test.cc:270–291` accordingly.

3. **R10 — Costs are lost.** `engine/run/src/run.cc:706–719` copies potentially large observation sets before starting the clock. Lines 109–121 and 401–410 discard `ObserveWork` on sampled solves and all accumulated solver work on failure. Start accounting before initialization and retain sampling and partial failure counts. Extend `run_test_util.h:233–245`, which currently omits the same counters.

4. **A2 — Cancellation bypasses a declared safe point.** `engine/run/src/run.cc:633–638` returns `infeasible` before checking cancellation requested at `selected`. Check first and test this case. Also, line 684 records `kRetried` when cancellation at `retry_scheduled` prevents the retry from starting. Distinguish scheduling from execution.

5. **R11 — The sink can change numerical decisions.** `engine/run/src/run.cc:217–221,280–283,322` retains caller-owned inputs across callbacks. A sink whose data points to the caller's targets can increase the tolerance at `estimated`, suppressing the retry. Snapshot numerical inputs before callbacks and test an input-mutating sink, following the solver observer precedent.

6. **Independent expectations are required.** `charges_test.cc:218–231` and `retry_test.cc:265–275,332–346` derive expected events, boundaries and cancellation points from `RunOde()` itself. `retry_test.cc:169–185,228–234` uses recorded estimates for expected decisions despite independently computing them. Use independently specified event sequences, computed work ratios and the recomputed estimates. Otherwise correlated errors can pass.

7. **Checks are weaker than the claims.** `charges_test.cc:144–175` omits the claimed joint-request clock-reading, individual elapsed-time and peak-memory checks. `interface_test.cc:74–85` can pass without a retry. Add those assertions and require the retrying event sequence.

**Non-blocking**

The 300-request arithmetic, twelve-event sequence and nine observable cancellation cases are consistent. The ten retries remain pending recorded evidence. Selection as time-only and the returned result as the in-memory record are reasonable interpretations. Scope, dependencies, layering, R8 and R9 look sound. The CLI overlap is appropriately pending.

Name and justify the numerical tolerance at `retry_test.cc:103` under coding standard §3.11. Document ownership and callback restrictions in `run.h`.

Read-only review of commit `041eb9691f88`. No configuration, build or tests run.

VERDICT: return
