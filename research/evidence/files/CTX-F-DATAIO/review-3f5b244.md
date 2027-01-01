SUBJECT: 2efcb6fe71039a1b0f629038f093e28af94503ac34db32555fcfc939b115f3b9

Reviewer: codex (codex exec --sandbox read-only, reasoning effort medium; it wrote none of the node). Local paths are shortened to <repo> and <home>.

## Findings ledger

| Previous finding | State | Assessment |
|---|---|---|
| 1. Stale append rollback | Fixed | The descriptor-size check prevents the reported sequential two-handle data loss. The regression checks surviving bytes with and without the file-size limit. |
| 2. Matrix Market entry counts | Fixed | Writer and reader share `EntriesFit()`. General and symmetric cases exercise the limit and its excess. |
| 3. Zero-extent ordering | Fixed | Both counting implementations validate extents before multiplication. Three zero positions are checked against independent images. |
| 4. Atomic replacement scope | Fixed | The claim distinguishes whole-file replacement from in-place append. A separate rollback qualification remains necessary below. |
| 5. Rejected frame writes nothing | Fixed | Bytes are captured before rejection, compared immediately afterwards and checked against an independent image after another successful append and close. |
| 6. Independent append references | Fixed | Hand-built frame images determine layout and cut positions. Decoded fields are compared with the supplied values. |
| 7. Exhaustive, isolated refusal tests | Open | Several fixtures and missing cases are repaired. The revised universal claim still exceeds the checks described below. |
| 8. Invalid-path directory | Fixed | Embedded-NUL paths now resolve inside the observed temporary directory. The atomic-write test checks the earlier contents. |
| 9. Four-component VTK | Fixed | Independent expected text covers four components and successful unstructured file output. |
| 10. Checkpoint preservation | Fixed | The rejected write is checked byte for byte, including directory contents. The preservation guarantee is qualified to pre-rename rejection. |
| 11. HDF5 ownership and acceptance | Open | The governing acceptance and ADR remain unchanged. Configuration still fails unconditionally when enabled. |

The previous non-blocking Matrix Market documentation, restoration and CSV-count observations are fixed. The module dependency metadata remains open.

## Blocking findings

### 7. A1 — The revised exhaustive refusal claim still exceeds the tests

`research/claims/CLM-DATAIO-FILES.yaml:30–39` promises an isolated test for every listed refusal, with explicit exceptions.

- `foundation/io/data/include/imce/foundation/io/data/matrix_market.h:136–139`, `src/matrix_market.cc:218–223`, `tests/matrix_market_test.cc:243–252`. The newly documented array product refusal has no above-limit test. The existing dimensions `2147483648 2147483648` give exactly `2^62`. Removing the product guard would leave that test passing. Add an array size line `2147483649 2147483648` and require `kShape` and `"Matrix Market: size out of range"`. The product is representable.
- `foundation/io/data/tests/container_test.cc:790–815`. The negative-extent case changes both the extents and the payload of the valid two-element dataset. An implementation that validates negative extents only when the payload is empty would pass this case. Change only the extent of the original dataset, or start with a valid empty dataset and change its zero extent to `-2`.
- `foundation/io/data/include/imce/foundation/io/data/append_stream.h:86–96,129–131`, `src/append_stream.cc:187–191,214–216,251–254`, `tests/append_stream_test.cc:114–218,289–318`. The newly introduced descriptor-examination failure and the existing write-open and close failures have no corresponding checks or stated exceptions. For example, a valid readable stream without write permission under an unprivileged account reaches the write-open refusal. Returning the wrong status there would pass the suite. Add deterministic cases where feasible and explicitly exclude unexercised system failures from the universal claim.
- `foundation/io/data/include/imce/foundation/io/data/container.h:447–448`, `src/container.cc:276–300`. The encoded-file-length refusal beyond `SIZE_MAX` is also outside the tested cases and absent from the exceptions. The existing oversized-product fixtures exercise element counting before file-length calculation. Qualify the claim for this unconstructible file size or test the length calculation independently.

The distinct-section fixtures, matching rank-nine payload, symmetric-array fixture, `DatasetValues` rank and overflow cases, and failed-header cleanup test otherwise address the earlier examples.

### 11. A1 — Optional HDF5 remains assigned and undelivered

`research/contexts/CTX-F-DATAIO.yaml:17–19`, `docs/decisions/0016-numerical-providers.md:58–62,127–129`, `foundation/io/data/CMakeLists.txt:28–35`.

An installation with HDF5 available still fails configuration with `IMCE_WITH_HDF5=ON`. The accepted ADR assigns the provider and parity test to this node. The proposed claim discloses the omission accurately, but the committed specification still requires delivery.

The lead must record the deferral in the governing scope and provider ownership, with a test of the intended configuration refusal, or the assigned provider and parity test must be delivered. This remains a blocker even though the governing files are outside this node's ownership.

### 12. A1 — Overlapping appends through separate handles can still corrupt the stream

`foundation/io/data/include/imce/foundation/io/data/append_stream.h:45–46,81–89`, `foundation/io/data/src/append_stream.cc:213–242`, `research/claims/CLM-DATAIO-FILES.yaml:15–20`.

The documented usage permits two threads in one process, each owning a different stream on the same file. Both can finish `fstat` at the original length before either writes. Their separate length and payload writes can then interleave as length A, length B, payload A, payload B. Both calls can report success, while the resulting stream fails decoding.

A second possible ordering lets A complete successfully after B's size check, followed by B failing and truncating to the original length, removing A's completed frame.

Serialize the size check, writes, flush and rollback across handles to the same file, or explicitly require callers to serialize all appends to each file across handles and threads. Align the claim and public contract with that choice. If overlapping calls remain supported, add a controlled two-handle regression.

### 13. A1 — The new append rollback guarantee omits cleanup failure

`research/claims/CLM-DATAIO-FILES.yaml:15–18`, `foundation/io/data/src/append_stream.cc:158–161,234–239`, `foundation/io/data/include/imce/foundation/io/data/append_stream.h:87–89`.

The claim states that a failed write or flush cuts the file back and that failed header creation removes the file. The implementation closes the stream if `ftruncate` also fails, potentially leaving a partial frame. It also ignores an unsuccessful `unlink` during header cleanup.

For example, a partial write followed by a filesystem error during truncation leaves the partial frame in place. The header already acknowledges this outcome for append rollback.

Qualify both guarantees on successful cleanup, describe the closed-stream outcome after failed rollback, and distinguish the tested `EFBIG` recovery from untested secondary system failures.

### 14. A2 — The checkpoint claim attributes an untested directory-flush failure to the restart test

`research/claims/CLM-DATAIO-CHECKPOINT.yaml:9–20`, `research/claims/CLM-DATAIO-FILES.yaml:36–39`, `foundation/io/data/src/atomic.cc:88–102`, `foundation/io/data/tests/data_files_test.cc:413–480`.

The revised checkpoint claim includes a reported post-rename directory-flush failure among the outcomes demonstrated by `imce.foundation.io.data.data_files`. The files claim explicitly acknowledges that this failure has no test.

An implementation that silently returned success when `SyncDirectory()` failed would pass the checkpoint cases. The new byte-preservation check exercises an encoder rejection before replacement.

Separate the documented post-rename behavior from the tested outcomes in the checkpoint claim, or add a controlled directory-sync failure and verify the returned error and replacement contents.

## Non-blocking observations

- `docs/architecture/modules.csv:6` still lists only `foundation.core` for `foundation.io`, despite the scalar dependency in `foundation/io/data/include/imce/foundation/io/data/container.h:57`. Reconcile the metadata through its owner. The context expressly includes `CTX-F-SCALARS`.
- `foundation/io/data/CMakeLists.txt:2–4` still describes append streams among files written atomically. Update the introductory comment to match the corrected claim.
- `foundation/io/data/tests/container_test.cc:878–881` says the no-zero counterpart overflows in each check, but that particular assertion calls only `MakeDataset()`. The other paths have separate overflow fixtures. Clarify the comment.

## Review scope

Reviewed the committed changes from `2134bf4eb3f0` through `3f5b24400c78`, both commit messages, the generated brief, affected implementation and tests, proposed claims and previous review record. The previous report's SHA-256 matches its evidence record.

All 17 changed files lie within the declared output or this node's research records. I found no weakened existing test, upward layer dependency or engine-invariant violation. The uninterrupted simulation remains an independent continuation reference for A2.

Both claims remain proposed with empty evidence lists. No recorded test round exists to assess. I did not build the project or run ctest.

VERDICT: return
