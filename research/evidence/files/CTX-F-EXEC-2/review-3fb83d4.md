SUBJECT: 05329ebd112606ac08bbe5cdb3c54f957adf35b30b810c2d9ee83cfc44ad794c

Reviewer: codex (codex exec --sandbox read-only, reasoning effort medium; it wrote none of the node). Local paths are shortened to <repo> and <home>.

## Findings ledger

| Previous finding | State | Assessment |
|---|---|---|
| 1. Empty-range overflow | Fixed | Extents are validated before multiplication. Regression tests cover all three zero placements and invalid neighboring extents. |
| 2. Floating-point bound | Fixed | The header, interface and claim consistently delimit the guarantee. The float boundary test uses an independent exact sum. |
| 3. Empty reducer identities | Fixed | All six reducer families are exercised, including a user-supplied nonzero identity. |
| 4. Extrema ordering | Fixed | Rank-2 ArgMax, reversed tree visitation and both signed-zero arrangements are covered. |
| 5. Exactly-once test race | Fixed | Only the first atomic visitor writes the ordinary output element. |
| 6. OpenMP execution and thread counts | Open | Actual teams are observed for some requested counts. The A2 claim exceeds that coverage. |
| 7. Stream completion | Fixed | Outstanding work and completion are observed directly on the selected stream around the context fence. |
| 8. Interface probe | Fixed | The probe rejects static factories and incorrectly typed numeric entries. Both reported mutants are covered. |
| OpenMP dependency inventory | Open, non-blocking | The follow-up is now committed. The inventory decision remains outstanding. |
| Reducer naming and execution order | Fixed | Previous assessment stands. |
| A3 extensibility | Fixed | Previous assessment stands. |
| Scope, independent references and invariants | Fixed | The incremental changes remain within scope. See the coverage observation below. |
| New finding 9. Serial caller identity | Open | The new test cannot establish which host thread executes the serial body. |

## Blocking findings

Paths under `tests/` are relative to `foundation/runtime/exec2/`.

### 6. A2 — Three claimed OpenMP thread counts remain unobserved

`tests/openmp_test.cc:103–135`, `tests/reproducible_test.cc:198–210`, `research/claims/CLM-EXEC2-REPRODUCIBLE.yaml:19–21,31–32`.

The reproducibility claim names explicit teams of 1, 2, 3, 4 and 7 threads and states that `.openmp` observes those counts. The observation test requests only 1 and 3. The numerical test constructs the remaining contexts without observing their teams.

**Failing scenario:** An implementation that honors requests for 1 and 3 threads but substitutes 3 for requests of 2, 4 and 7 passes the new observation tests. Its reproducible sums retain the expected bits.

**Fix:** Observe all five explicit counts with dynamic adjustment disabled. Increase `ReduceTeam` from six chunks to at least seven so every requested worker can participate in the reproducible reduction. Alternatively, delimit the claim to the counts actually observed and distinguish the remaining requested configurations.

### 9. A1 — The serial test does not establish caller identity

`tests/openmp_test.cc:48–65,154–162`, `research/claims/CLM-EXEC2-PRIMITIVES.yaml:39–40`.

`ASerialContextRunsOnTheCallingThreadAlone` checks OpenMP team size and thread number. Outside an OpenMP parallel region, an independent host worker also reports size 1 and thread number 0.

**Failing scenario:** Dispatch serial execution to a separate `std::thread` and join it before returning. Both primitives pass the assertions despite executing on a different thread from the caller.

**Fix:** Capture `std::this_thread::get_id()` before dispatch and atomically record any body invocation whose thread ID differs. Assert that no mismatch occurred for the serial loop and both serial reduction modes.

## Non-blocking findings

- `tests/execute_test.cc:183–188,209–254` replaces the previous `Range<2>(0, 5)` identity case with exclusively rank-3 cases. The new reducer coverage is stronger, but the previous rank-2 execution coverage was lost. Retain the original case alongside the new cases to preserve regression coverage.
- `research/runs/CTX-F-EXEC-2.jsonl:2` now records the OpenMP dependency follow-up. ADR 0016 rule 5 and OS binding rule 8 still require resolution of the inventory decision.

## Review scope

I reviewed the committed incremental diff and both commit messages from `5ce5029920c5` through `3fb83d414acd`, the generated brief, acceptance items, claims, implementation, tests and records. The brief matches the requested subject. The prior review record matches its saved report digest.

The changes stay within the declared outputs and node records. The added numerical references are independent of the implementation. I found no new layer or engine-invariant violation.

All three claims remain proposed. The evidence round is pending. This was a static review without a project build or ctest execution.

VERDICT: return
