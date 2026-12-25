SUBJECT: 8100ae9cf0bd93d345700e22480bcf178c7e4996ed13cb41f6770645da4cadaa

Reviewer: codex (codex exec --sandbox read-only, reasoning effort medium; it wrote none of the node). Local paths are shortened to <repo> and <home>.

## Findings ledger

| Previous finding | State | Assessment |
|---|---|---|
| 1. Empty-range overflow | Fixed | All three placements of the zero extent remain covered. |
| 2. Floating-point bound | Fixed | Independent reference, exact accumulator and bound checks remain intact. |
| 3. Empty reducer identities | Fixed | All six reducer families remain covered. |
| 4. Extrema ordering | Fixed | Tie, signed-zero and NaN regressions remain intact. |
| 5. Exactly-once test race | Fixed | Atomic counting and first-visitor writes remain intact. |
| 6. OpenMP execution and thread counts | Fixed | Team sizes and participation remain checked for both primitives and reduction modes. |
| 7. Stream completion | Fixed | Outstanding-work and post-fence checks remain intact. |
| 8. Interface probe | Fixed | Compilation probe and mutant coverage remain intact. |
| OpenMP dependency inventory | Fixed | `docs/dependencies.json:16` supplies the required provider entry. |
| Reducer naming and execution order | Fixed | `InputType` remains consistent throughout the implementation. Execution order is unchanged. |
| A3 extensibility | Fixed | Device ordinal and process-group semantics remain intact. |
| Scope, independent references and invariants | Fixed | Changed inputs preserve the node’s acceptance and independent expectations. |
| 9. Serial caller identity | Fixed | Every invocation still checks the calling thread. |
| Rank-2 empty-range regression coverage | Open, non-blocking | The former rank-2 identity case remains absent. |
| Missing review-2 run-log event | Fixed | The event remains at `research/runs/CTX-F-EXEC-2.jsonl:4`. |
| Custom reducer source compatibility | Open, non-blocking | Independently authored reducers using only `input_type` still require migration to `InputType`. |

## New findings

No new blocking defect found.

One non-blocking observation concerns the documented OpenMP minimum version, discussed below.

## Incremental verification

I examined the committed range `7abf13d32016..8632cdd39e13`, its commit messages, the generated brief, the node’s implementation and tests, and the relevant prerequisite and evidence records.

The node’s owned outputs, context acceptance items and three claim specifications are unchanged. The claim-file differences consist of verification bookkeeping, evidence citations and sealing information.

### A1 — Execution primitives and OpenMP

The dependency inventory now agrees with the implementation.

| Requirement | Committed evidence |
|---|---|
| Provider and consumer | `docs/dependencies.json:16` identifies OpenMP and `foundation/runtime/exec2` under CTX-F-EXEC-2. |
| Optional, default OFF | `foundation/runtime/exec2/CMakeLists.txt:39–41` |
| C++ component discovery | `foundation/runtime/exec2/CMakeLists.txt:42` uses `find_package(OpenMP REQUIRED COMPONENTS CXX)`. |
| Imported target | `foundation/runtime/exec2/CMakeLists.txt:43` publicly links `OpenMP::OpenMP_CXX`. |
| Compiler-provided runtime and licence | The inventory agrees with ADR 0016, line 59. |
| Serial fallback | The implementation retains serial execution independently of OpenMP availability. |

`research/contexts/CTX-F-FACTOR.yaml:26–32` explicitly assigns the outstanding inventory entry to CTX-F-FACTOR. This resolves the previous dependency follow-up under the recorded lead decision.

The reducer, range, context, OpenMP participation, serial caller and interface assertions remain unchanged. No test weakening was found.

### A2 — Reproducibility and agreement

The revised provider decision introduces no change to reduction order, arithmetic, deterministic execution, stream handling or tolerances.

`foundation/runtime/exec2/tests/reproducible_test.cc` retains its independent implementation of the documented reduction order, exact integer accumulation, floating-point bound checks, bitwise comparisons and sequential references for the other reducers.

The changed prerequisites introduce no dependency on production reduction results for expected values.

### A3 — Extensibility

The execution context continues to carry the device ordinal and process group. The accessor, unsupported-device, negative-ordinal and stream tests remain intact.

Neither the revised provider ownership nor the narrowed exports introduce a single-device or single-process assumption into the public interfaces.

## Prerequisites and scope

The lead decision is recorded at `research/runs/CTX-SCOPE-2.jsonl:34`. Subsequent events record the re-verification and glue.

`research/glue/CTX-SCOPE-2.json:99–102` exports exactly the revised provider decision and second port map. CTX-F-EXEC-2 does not consume the removed capability-manifest or capability-test exports.

The ADR 0016 changes concern cuSPARSE ownership, the meaning of the Node column and the corresponding consequences. The OpenMP row and applicable provider rules remain unchanged.

The runtime implementation and interface are unchanged across the reviewed range. No new layer violation, engine-invariant violation or unauthorized change attributable to this node was found.

## Evidence

I verified the archived SHA-256 digests of all six round-2 execution results and the review-4 report against their committed sources at `8214456`. The historical logs support their recorded passing verdicts, including the GCC debug rerun and OpenMP 4.5 detection.

The current brief correctly identifies those results as stale against the changed prerequisite exports. It also reports the unresolved earlier GCC failure and the outstanding integration evidence for `foundation` and `foundation/runtime`.

The current round must supply fresh qualifying results before sealing and gluing. This acceptance covers the requested review subject independently of that pending round.

## Non-blocking findings

- `foundation/runtime/exec2/tests/execute_test.cc:183–254` still omits the former `Range<2>(0, 5)` identity regression. Restore it alongside the rank-3 cases.
- `foundation/runtime/exec2/include/imce/foundation/runtime/exec2/reducers.h:60` retains the source-level compatibility change for custom reducers. No affected repository consumer was identified.
- `docs/dependencies.json:16` records OpenMP 4.5, while `foundation/runtime/exec2/CMakeLists.txt:42` requests no explicit minimum version. The recorded GCC OpenMP configuration detected 4.5, so this creates no demonstrated failure in the reviewed environment. Consider enforcing the documented minimum during discovery.

The generated brief matches the requested digest and HEAD `8632cdd39e13`. This was an independent static review. I did not build the project or run ctest.

VERDICT: accept
