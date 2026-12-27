SUBJECT: f00708b13b4be2de3b499f87286a41efbca5764bcb0c8b346a9d733755aaaf1e

Reviewer: codex (codex exec --sandbox read-only, reasoning effort medium; it wrote none of the node). Local paths are shortened to <repo> and <home>.

## Findings ledger

| Previous finding | State | Assessment |
|---|---|---|
| 1. A1 — Request copied before first clock reading | Fixed | `Runner::Start()` reads the clock before copying and validating the request. The mutation regression checks five attempts and `target_met`. |
| 2. A1 — Incomplete callback and reuse comparisons | Fixed | The new helpers compare all generic result fields except peak memory and compare retained ODE values. The expanded sample coverage claim has a separate gap below. |
| 3. A1 — Removed selection-basis assertions | Fixed | `ExpectParity()` again checks prediction, infeasible and pre-selection cancellation against the legacy selection. The expanded coverage claim has a separate gap below. |

The ten findings already resolved in review 2 remain fixed.

## New blocking findings

### 1. A1 — Direct family parity covers fewer requests than claimed

`engine/run/adapter/tests/ode_parity_test.cc:102–142,436–443,470–498`, `research/claims/CLM-ADAPTER-FAMILY.yaml:77–86`.

The claim says every listed request also runs through `RunFamily()` and checks its events and basis.

- `CallerChangesNothing` never invokes `BasisOf()` or directly runs the generic family.
- `Refusals` compares only the legacy and wrapper streams. `BasisOf()` discards its recorder and skips event comparison on errors. For missing observation times, family creation itself fails.
- `BasisOf()` defaults to `kNone` on failure, so an unsuccessful direct run can satisfy the expected basis for pre-selection cancellation without comparing events.

For example, a direct family run emitting an extra event before refusing an invalid tolerance would escape the claimed direct-stream comparison. A failed direct cancellation run could also pass the `kNone` assertion.

**Fix:** Require successful direct runs whenever wrapper parity expects success. Compare the direct recorder on refusals, distinguish creation failures, and include the meddling case. Alternatively, narrow the claim to the successful cases actually checked and retain explicit success assertions for those cases.

### 2. A1 — The reuse test never exercises delivered sample values

`engine/run/adapter/tests/ode_parity_test.cc:313–324,518–543`, `engine/run/adapter/src/ode_family.cc:334–339,440–471`, `research/claims/CLM-ADAPTER-FAMILY.yaml:88–90`.

`FamilyIsReusable` uses `RetryCase()`, which requests only the endpoint. Although the fixture supplies observation times, `OdeFamily::Create()` copies them only for a sampled target. Both retained sample vectors are therefore empty.

A regression that corrupts a delivered sample only on the second use of a family would pass the new comparison. The claim explicitly describes checking delivered samples as bits.

**Fix:** Add a reuse case with a sampled or joint target, assert that retained samples are nonempty with the expected size, and compare them across runs. Alternatively, narrow the claim to the endpoint-only reuse case.

## Non-blocking observations

- The sampled-target refusal now precedes the first clock reading, resolving the earlier ordering observation.
- `engine/run/adapter/src/ode_family.cc:370–372` still clears retained values only when `Candidates()` runs. Cancellation before selection can leave a reused family's previous values visible through its accessors.
- The incremental commit stays within the permitted outputs and node records. The recorded review-2 report matches its SHA-256. Both claims remain proposed.
- I reviewed the committed diff, log, brief, implementation, tests and records independently. I found no new production defect in the incremental changes. I did not build the project or run tests.

VERDICT: return
