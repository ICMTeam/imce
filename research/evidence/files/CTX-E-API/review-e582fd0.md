SUBJECT: 4b82f26118fc9d90c7a98e81ef3a6f21ff8eea741407c21750351fd31de68ffe

Reviewer: codex (codex exec --sandbox read-only, reasoning effort medium; it wrote none of the node). Local paths are shortened to <repo> and <home>.

## Findings ledger

| Previous finding | State | Assessment |
|---|---|---|
| 1. Callback corruption | Fixed | The run and both record constructors use snapshots. Both callback types are exercised against an undisturbed baseline. |
| 2. Parsing order | Fixed | The overwriting clock distinguishes parsing before, between and after the first two readings. |
| 3. Accounting boundaries | Fixed | The claim and interface distinguish selection, early cancellation and record construction. The new cancellation case checks the 10-second control charge. |
| 4. Elapsed-time overflow | Fixed | Checked subtraction covers validation, execution, record completion and refusal. Failure publication handles unrepresentable elapsed time. |
| 5. Replay comparison | Fixed | Both results are required and compared field by field, excluding peak memory as documented. |
| 6. Work clock | Fixed | The observer count must be positive and agree with independently accumulated attempt work, clock advancement and charged wall time. |
| 7. Terminal events and cancellation | Open | The budget terminal, reference stream, safe-point expectations and cancellation count are corrected. The claimed equality of cancellation streams remains incompletely checked. A previous minimum-length assertion was also removed. |
| 8. Refusal diagnostics | Fixed | Individual violation messages are compared alongside pointers and keywords. |
| Non-blocking allocation handling | Fixed | `CheckProvenance()` preserves `kAllocation`. |
| Previous scope and layer observations | Fixed | The incremental changes remain within declared outputs and node bookkeeping. |
| Previous pending evidence | Open, non-blocking | Both claims remain proposed. The new test round and aggregate integration evidence are pending. |

## Blocking findings

### 1. Cancellation stream comparison remains weaker than the revised claim (A2, previous finding 7)

`engine/solve/tests/end_to_end_test.cc:228–235,264–290`  
`research/claims/CLM-SOLVE-END-TO-END.yaml:19–26`

The stopped cases compare only event kinds and step counts against the reference prefix. The cases where cancellation arrives too late compare only event kinds. Neither comparison establishes that the delivered events are the uncancelled events as claimed.

For example, a forwarding defect that changes the sink's `assessed` state to `cancelled` when cancellation arrives at the final `estimated` event would pass the late-cancellation assertions. The returned result and stored record could correctly remain completed. Replay compares those results and never examines that corrupted sink event.

The revision also removes the previous `ASSERT_GE(events, 7U)`. The five-stopped-cases threshold can be satisfied by four safe points and the pre-call case without establishing that the reference stream contains the original minimum number of events.

Restore the minimum-length assertion. Compare every `RunEvent` field of the delivered prefix against the reference prefix, and every delivered event against the reference when cancellation arrives too late. Reuse the field comparisons in `ExpectSameEvents()` and check that the delivered events agree with the corresponding result events.

### 2. The new callback test leaves an observed stream unchecked (A1)

`engine/solve/tests/solve_test.cc:595–598,621–645`  
`research/claims/CLM-SOLVE-ENTRY.yaml:49–51`

The claim says every stream has consecutive sequence numbers and exactly one terminal event, its last. The new `Meddler::Notify()` discards the event and records only whether it was called.

A regression that stops forwarding events after the sink changes the caller's options would satisfy `meddler.done`, preserve the numerical result and record, and pass replay. The callback's stream could contain only `request_started`, violating the claimed terminal-event guarantee.

Have the meddling sink retain every event and apply `ExpectWellFormedStream()` to it. Check that the first mutation occurs at `request_started` and that the stream ends with `assessed`. Attach a recorder to the step-observer case as well.

## Non-blocking observations

- `engine/solve/include/imce/engine/solve/solve.h:220–222` still describes `read_time` as part of selection when the request ran. Align this member documentation with the corrected file-level explanation for pre-selection cancellation.
- `engine/solve/src/solve.cc:257–261,301–304` takes another clock reading through `Fail()` when the final elapsed-time calculation fails after `assessed`. Publication is suppressed correctly, but this extra reading deserves clarification against the header's exact reading schedule.
- The previous failed review is preserved, and its report's SHA-256 matches `EVD-API-REVIEW-1`. The incremental commit changes only the declared outputs and permitted research records. I found no new layer violation or normal-path reference lookup.

I reviewed the committed incremental diff and its commit message at `e582fd042085`. The generated brief matches the requested subject. I did not build the project or run tests. The pending test and integration evidence does not independently determine this verdict.

VERDICT: return
