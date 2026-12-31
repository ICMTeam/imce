SUBJECT: 6f5695de83872da53bcf97a41bd6a1cf4e6a878bb264a5e48c0e5297dca6c0c8

Reviewer: codex (codex exec --sandbox read-only, reasoning effort medium; it wrote none of the node). Local paths are shortened to <repo> and <home>.

## Findings ledger

| Previous finding | State | Assessment |
|---|---|---|
| 1. Stale append rollback | Fixed | The descriptor-size check and sequential two-handle regression remain intact. |
| 2. Matrix Market entry counts | Fixed | Shared count validation and boundary tests remain intact. |
| 3. Zero-extent ordering | Fixed | Both counting implementations and their independent image checks remain intact. |
| 4. Atomic replacement scope | Fixed | The claim and CMake introduction distinguish whole-file replacement from in-place append. |
| 5. Rejected frame writes nothing | Fixed | Immediate byte comparison and subsequent successful append remain tested. |
| 6. Independent append references | Fixed | Hand-built frame images and field comparisons remain intact. |
| 7. Exhaustive, isolated refusal tests | Fixed | The new array product case checks the expected code and message. The negative-extent fixture changes only the extent. Untested system failures and encoded-length overflow are explicitly excluded. |
| 8. Invalid-path directory | Fixed | The observed temporary directory and earlier-content checks remain intact. |
| 9. Four-component VTK | Fixed | Independent expected text and successful unstructured file output remain covered. |
| 10. Checkpoint preservation | Fixed | Byte preservation and directory contents remain checked after encoder rejection. |
| 11. HDF5 ownership and acceptance | **Open** | A1 and ADR 0016 still assign the provider and parity test to this node. Enabling HDF5 still unconditionally fails configuration. |
| 12. Overlapping appends | Fixed | The public contract and claim require caller serialization across streams, threads and processes. The size check is explicitly distinguished from locking. |
| 13. Append cleanup failure | Fixed | The claim qualifies rollback and removal on successful cleanup. The header documents possible residual files and closed-stream behavior. |
| 14. Checkpoint directory-flush coverage | Fixed | The checkpoint claim explicitly identifies post-rename directory-flush failure as untested. |

No new blocking findings.

## Blocking finding

### 11. A1 — Optional HDF5 remains undelivered

`research/contexts/CTX-F-DATAIO.yaml:17–19`, `docs/decisions/0016-numerical-providers.md:58–62,127–129`, `foundation/io/data/CMakeLists.txt:29–36`, `research/claims/CLM-DATAIO-FILES.yaml:31–33`.

**Failing scenario.** On a host with HDF5 installed, configuring with `IMCE_WITH_HDF5=ON` reaches an unconditional `FATAL_ERROR`. No HDF5 reader, writer or provider parity test exists. The proposed claim accurately discloses this omission, but the committed acceptance and provider assignment still require delivery.

**Fix.** Deliver the optional provider and parity test, including the required dependency declaration, or have the lead formally defer the capability in the governing scope and provider ownership and test the intended configuration refusal.

This remains a blocker pending the lead decision identified by the implementer.

## Non-blocking observations

- `docs/architecture/modules.csv:6` still lists only `foundation.core` for `foundation.io`, despite the scalar dependency at `foundation/io/data/include/imce/foundation/io/data/container.h:57`. Reconcile the metadata through its owner. The context already declares `CTX-F-SCALARS`.
- `research/claims/CLM-DATAIO-FILES.yaml:15–21` retains an unconditional introductory phrase about header removal before giving the correct cleanup qualification. Consolidating these into one qualified statement would remove ambiguity.
- The previous CMake introduction and zero-extent test comment observations are fixed.

## Review scope

Reviewed both commits in `3f5b244..767c40361356`, their messages, the generated brief, the affected implementation, tests, claims and evidence records. The generated subject matches the requested digest. The previous report's SHA-256 matches `EVD-DATAIO-REVIEW-2`.

All nine changed files are within the declared output or this node's research records. I found no weakened test, upward layer dependency or engine-invariant violation. The new array fixture uses a representable product of \(2^{62}+2^{31}\), independently establishing the above-limit case. The uninterrupted simulation remains an independent continuation reference for A2.

Both claims remain proposed with empty evidence lists. The reported development trial and mutation result have no committed test records to assess. I did not build the project or run ctest.

VERDICT: return
