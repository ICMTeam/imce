SUBJECT: 990216bf82bd0058793fcb748177aa28f7905ad802db0b187a2b275f7eb6465d

Reviewer: codex (codex exec --sandbox read-only, reasoning effort medium; it wrote none of the node). Local paths are shortened to <repo> and <home>.

## Findings ledger

| Previous finding | State | Assessment |
|---|---|---|
| 1. R8 — Estimates without realised solves | Fixed | Every level must be solved. Both omitted-solve cases are tested. |
| 2. R11 — Callback mutation | Fixed | The driver owns the request, weights and tolerances before publishing events. The new test has a coverage gap described below. |
| 3. R10 — Preparation accounting | Fixed | `RunOdeFamily()` starts the clock before family preparation. The manual-clock test checks charges and budget enforcement. The generic request-copy ordering claim has a separate discrepancy below. |
| 4. A1 — Reuse and mismatched conversion | Fixed | `Candidates()` clears prior attempts and selection. Conversion is private to the run that produced its inputs. |
| 5. A1 — Selection refusal parity | Fixed | Target validation follows `request_started` and its safe point. The additional refusal cases compare codes and event streams. |
| 6. A2 — Unsupported methods | Fixed | Admissibility requires an executable method. Mixed and unsupported-only catalogues are tested. |
| 7. A2 — Unbounded prediction | Fixed | `Fits()` rejects the sentinel, including under the large-budget stationary-clock regression. |
| 8. A1 — Missing parity fields | Fixed | Card decisions, raw differences, status fields and both meddling streams are compared. |
| 9. A2 — Skipped joint estimate | Fixed | The loop compares every available target independently of earlier tolerance failures. |
| 10. A1/A2 — Missing assertions | Fixed | The refined empty-level case, whole-sum comparison, infeasible assertions, unstable exclusion and unavailable-estimate paths are covered. |

## New blocking findings

### 1. A1 — The generic request is copied before the claimed first clock reading

`engine/run/adapter/src/adapter.cc:90–99,645–651,756–760`; `research/claims/CLM-ADAPTER-FAMILY.yaml:15–18`; `research/interfaces/adapter.json:46`.

Without `FamilyControl::start`, the `Runner` constructor copies `request_` and captures `limit_seconds_` before `Start()` calls `clock_.Now()`. The claim, interface and header explicitly place the request copy after that reading.

A clock that changes the caller's refinement limit from 1 to 4 on its first reading exposes the discrepancy. The midpoint fallback whose target is first met by candidate 4 still uses limit 1 and finishes after two attempts. The documented ordering would use limit 4.

Take the first reading before snapshotting the generic request, validate the snapshot and derive the budget from it. Add a first-reading mutation test. Alternatively, explicitly document the actual ordering in the claim, interface and header if the earlier snapshot is intentional.

### 2. A1 — The new callback and reuse checks establish less than their claims

`engine/run/adapter/tests/family_test.cc:867–875`; `engine/run/adapter/tests/ode_parity_test.cc:478–495`; `research/claims/CLM-ADAPTER-FAMILY.yaml:41–44,78–80`.

`Family.CallerChangesNothing` compares event kinds, attempt count, state, verdict outcome and one tolerance. A changed event's steps or elapsed time, a different attempted candidate with the same attempt count, or a changed estimate that preserves the outcome would pass. The claim says the events and attempts are unchanged.

`FamilyIsReusable` compares candidate indices, work counters and estimates, but omits attempt status, time, refinement decision, predicted refinement time and recorded verdict. It also checks only the count of the family's retained attempts. A stale delivered endpoint on the second run would escape detection.

Compare complete event streams and `FamilyAttempt` fields in both tests. Save and compare the retained ODE attempt values across runs, including endpoints, samples and optional work counts. Alternatively, narrow the respective test claims to the fields actually checked.

### 3. A1 — The parity rewrite removes selection-basis assertions

`engine/run/adapter/tests/ode_parity_test.cc:150–156,234–249`.

The previous `ExpectParity()` checked the generic basis against the legacy selection for every parity request, including `kNone` before selection. The rewrite removes those assertions and the separate infeasible-basis assertion without equivalent ODE coverage.

For example, assigning `kPrediction` instead of `kNone` on cancellation before selection would leave the converted `OdeRunResult` unchanged and pass the revised parity comparison. Similarly, an incorrect basis on an ODE-specific infeasible selection can disappear during conversion.

Restore the basis assertions through a direct `RunFamily()` check on the ODE family alongside wrapper parity. The private conversion need not be reopened.

## Non-blocking observations

- `engine/run/adapter/src/ode_family.cc:370–372` clears retained values only when `Candidates()` runs. A reused family cancelled at `request_started` still exposes the previous selection and attempts through its accessors. Clarifying their lifetime or clearing them at run entry would avoid ambiguity.
- `engine/run/adapter/src/ode_family.cc:732–738` reads the clock before refusing a sampled target without observation times. `engine/run/src/run.cc:967–975` refuses before reading it. The claimed refusal comparisons cover codes and events, which remain consistent.
- The incremental commit stays within the permitted outputs and node records. The previous failure report matches its recorded SHA-256. Both claims remain proposed, consistent with the pending evidence round.
- I reviewed the committed incremental diff, log, brief, implementation, tests and records independently. I did not build the project or run tests.

VERDICT: return
