SUBJECT: a5f3aa1092ca70564a409d336dc08160aa432b5571be98ad08139a423ca2f879

Reviewer: codex (codex exec --sandbox read-only, reasoning effort medium; it wrote none of the node). Local paths are shortened to <repo> and <home>.

## Findings ledger

| Previous finding | State | Assessment |
|---|---|---|
| 1. Callback corruption | Fixed | Input snapshots remain intact. |
| 2. Parsing order | Fixed | The overwriting-clock check remains intact. |
| 3. Accounting boundaries | Fixed | Timing, budget and early-cancellation checks remain intact. |
| 4. Elapsed-time overflow | Fixed | Checked subtraction and reading-count assertions remain intact. |
| 5. Replay comparison | Fixed | Field comparisons remain intact outside the declared ASan exception. |
| 6. Work clock | Open | The ASan exception removes the indirect check of stored wall time. See F1. |
| 7. Terminal events and cancellation | Fixed | Event-count and terminal-event assertions remain intact. |
| 8. Refusal diagnostics | Fixed | Violation pointers, keywords and messages remain checked. |
| Review 2.1. Cancellation stream comparison | Fixed | Full stream comparisons remain intact. |
| Review 2.2. Callback stream observation | Fixed | Both callback cases retain their stream and mutation checks. |
| Allocation handling | Fixed | `CheckProvenance()` preserves `kAllocation`. |
| `read_time` documentation | Fixed | Documentation agrees with early-cancellation accounting. |
| Extra clock reading | Fixed | Post-assessment failure handling and reading-count assertions remain intact. |
| Scope and layers | Fixed | The three node-specific commits change only the end-to-end test and its claim. |
| Pending evidence | Open | Round 5 was recorded and sealed. Replacement evidence for this subject remains pending, as permitted for this round. |
| Review 3.1. Callback test compilation | Fixed | The corrected initialization remains intact. |

## Blocking finding

### F1. The work-clock test no longer verifies the stored wall time under ASan

**Locations:** `engine/solve/tests/end_to_end_test.cc:115–133,228–247`, `research/claims/CLM-SOLVE-END-TO-END.yaml:7–9,14–21`.

The claim promises that the test checks the record's wall time against the independently counted accepted steps. The ASan exception explicitly excludes replay identity and replay-result comparisons while retaining every other check.

Lines 237–240 check the observer, clock and live `OdeRunResult`. They never inspect the stored `run.charges.wall_time_ns`. Previously, replay identity supplied that check indirectly. The new early return removes it for all four work-clock cases under ASan.

**Failing scenario:** Suppose record construction writes zero to `run.charges.wall_time_ns` for a work-clock request with positive accepted steps, while preserving the correct live result and event times. The stored document and its canonical text agree. Zero satisfies the record schema. Replay reconstructs its clock from event times and reports a cost difference, which the ASan branch ignores. The test passes despite the incorrect stored wall time.

**Fix:** Before the ASan return, explicitly compare the stored record's `run.charges.wall_time_ns` with the independently counted steps converted from microseconds to nanoseconds. The existing assertion pattern in `engine/solve/tests/solve_test.cc:219–223` provides the JSON access method. Keep this assertion active under every configuration.

## Non-blocking observations

- The sanitizer detection and `AsUint64()` extraction match the declared exception. All four committed valid fixtures specify 268435456 bytes.
- The budget-stop and cancellation cases retain complete replay comparisons. The valid-file cases still check storage, readback, replay success and result presence.
- The broader ASan replay exemption is explicitly disclosed in the revised claim and identified as a lead decision. F1 concerns a separate retained promise.
- Process-wide peak memory remains an engine-level issue outside this change.
- The archived round-5 review matches its recorded SHA-256. The four CPU records identify the earlier reviewed commit. The brief correctly identifies stale evidence and the outstanding integration result naming `engine`.
- No production code, dependency, layer boundary or engine invariant changed in the three node-specific commits.

I reviewed the committed range `7a9efb1869f5..12ecd22e37c3`, its relevant commit messages, the generated brief, both claims, tests and records. The generated subject matches the requested digest. I did not build the project or run tests.

VERDICT: return
