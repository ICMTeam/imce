SUBJECT: 54cc69a215ccf3580fa69f01cede3e8f99ce07e9393901b5eaa5c8e7a9c1dacd

Reviewer: codex (codex exec --sandbox read-only, reasoning effort medium; it wrote none of the node). Local paths are shortened to <repo> and <home>.

## Findings ledger

| Finding | State | Assessment |
|---|---|---|
| 1. Stale append rollback | Fixed | Descriptor-size check and two-handle regression retained. |
| 2. Matrix Market entry counts | Fixed | Shared validation and boundary tests retained. |
| 3. Zero-extent ordering | Fixed | Counting implementations and independent image checks retained. |
| 4. Atomic replacement scope | Fixed | Whole-file replacement and in-place append remain distinguished. |
| 5. Rejected frame writes nothing | Fixed | Immediate byte comparison and subsequent successful append retained. |
| 6. Independent append references | Fixed | Hand-built images and field comparisons retained. |
| 7. Exhaustive, isolated refusal tests | Fixed | Previous fixtures and explicit exclusions retained. |
| 8. Invalid-path directory | Fixed | Directory and earlier-content checks retained. |
| 9. Four-component VTK | Fixed | Independent expected text and file output retained. |
| 10. Checkpoint preservation | Fixed | Byte and directory preservation checks retained. |
| 11. HDF5 ownership and acceptance | Fixed | Optional provider, dependency declaration and parity tests delivered. New coverage defects are listed below. |
| 12. Overlapping appends | Fixed | Caller serialization remains explicit. |
| 13. Append cleanup failure | Fixed | Cleanup qualification and closed-stream behavior retained. |
| 14. Checkpoint directory-flush coverage | Fixed | Untested post-rename failure remains disclosed. |
| 15. HDF5 parity for every kind | **Open** | Sparse-matrix kind is absent from the parity tests. |
| 16. HDF5 decoded-size guarantee | **Open** | Multiple hard links can multiply the decoded payload beyond the file size. |
| 17. HDF5 layout verification | **Open** | The independent inspection omits claimed properties for several datasets. |
| 18. Provider-disabled test selection | **Open** | The implementation under test can skip its own refusal test. |
| 19. Independent refusal expectations | **Open** | Encoder refusal expectations come from the same validation function used by the provider. |

## Blocking findings

### 15. A1 — HDF5 parity omits the sparse-matrix kind

`research/claims/CLM-DATAIO-FILES.yaml:35–39`, `foundation/io/data/tests/hdf5_files_test.cc:278–308`, `foundation/io/data/include/imce/foundation/io/data/container.h:91–96`.

**Failing scenario.** The claim promises parity for each kind. `Sample()` uses `kCollection`, and the additional loop covers `kArray`, `kCheckpoint` and `kCollection`. Nothing exercises `kSparseMatrix` through HDF5. A provider that rejects kind 2 would pass these tests.

**Fix.** Include `kSparseMatrix` and compare the original and decoded IMCE bytes for all four kinds. Prefer running the populated sample under each kind.

### 16. A1 — Stored-size validation does not bound the decoded payload

`foundation/io/data/include/imce/foundation/io/data/hdf5_files.h:34–45`, `foundation/io/data/src/hdf5_files.cc:433–450,523–532,613–625`.

**Failing scenario.** Construct a tracked root with the required attributes, one contiguous 1 MiB dataset and a second hard link to that dataset under another valid name. Both links pass the hard-link, object-type and individual storage-size checks. The decoder independently allocates and reads both payloads, returning 2 MiB of dataset bytes from a file containing roughly 1 MiB of data. Additional aliases amplify the discrepancy.

This contradicts the documented guarantee that decoded data is no larger than the file. The final `EncodeDataFile()` validation accepts distinct dataset names.

**Fix.** Enforce a checked cumulative payload budget against the input image size before allocating each dataset. Reject repeated dataset objects if layout 1 requires distinct storage. Add an independently constructed HDF5 hard-link regression with the expected refusal code and message.

### 17. A1 — Independent layout inspection is weaker than claimed

`research/claims/CLM-DATAIO-FILES.yaml:39–44`, `foundation/io/data/tests/hdf5_files_test.cc:371–413,454–465`.

**Failing scenario.** The test explicitly describes checking modification times for the root and every dataset, but examines only the root, `u8`, `c128` and `empty`. A writer that enables timestamps only for `f64` escapes this inspection. The repeated-encoding comparison can also pass when both writes occur within the same timestamp interval.

Likewise, `dims_of()` checks contiguous storage for only four of nine datasets. The independent layout inspection does not establish that property for the remaining five.

**Fix.** Iterate over the complete expected dataset list for timestamp and storage-layout checks, with independently specified expected dimensions for each dataset. Keep the existing type, compound-member and payload checks.

### 18. A1 — The disabled-provider test can skip the behavior it claims to verify

`foundation/io/data/tests/hdf5_files_test.cc:122–150`, `foundation/io/data/CMakeLists.txt:36–47,63–69`.

**Failing scenario.** In an OFF build, change the stub `Hdf5DataFilesAvailable()` to return true. The only HDF5 test skips, and the enabled-provider tests are compiled out. The executable can therefore succeed without checking any of the four promised `kUnavailable` results.

**Fix.** Select the disabled-provider test using the build configuration independently of the function under test. In the OFF branch, assert that availability is false and execute all four refusal checks. Retain the positive availability assertions in the ON branch.

### 19. A1 — Encoder refusal expectations are self-referential

`foundation/io/data/tests/hdf5_files_test.cc:709–722`, `foundation/io/data/src/hdf5_files.cc:639–645`, `foundation/io/data/src/container.cc:227–230`.

**Failing scenario.** The test obtains its expected status and message by calling `EncodeDataFile(bad)`. `EncodeHdf5DataFile()` calls that very function and returns its failure directly. An incorrect status or diagnostic from the shared validation is consequently accepted by this test on both sides.

This violates the independent-reference rule for the refusal expectation. The separate IMCE container suite provides useful coverage but does not make this expectation independent.

**Fix.** Assert `ErrorCode::kInvalidArgument` and the literal `data file: invalid name` against both the HDF5 encoder and writer. Retain the comparison with the IMCE implementation as an additional parity assertion.

## Non-blocking observations

- The previous `foundation.io` dependency metadata observation is resolved in `docs/architecture/modules.csv` and its README.
- `research/claims/CLM-DATAIO-FILES.yaml:15–21` retains the earlier unconditional introductory wording about header removal before qualifying cleanup success.
- `foundation/io/data/include/imce/foundation/io/data/hdf5_files.h:78–79` includes a trailing space in the documented dot-name diagnostic that the implementation and test omit.
- The HDF5 implementation uses little-endian memory types directly with native integer and real attribute objects. This works on the stated test host. Cross-endian attribute portability remains unestablished.
- Commit `2b38af0` also changes package and architecture outputs outside `foundation/io/data`. These belong to the coordinated layer-end work and require their owners’ review and evidence. The dependency entry is permitted shared-path work.

## Review scope

Reviewed the generated brief, incremental commit history and DATAIO-related changes in `767c40361356..12ecd22e37c3`, including the provider, tests, build integration, claims, dependency declaration and previous review record. The generated subject matches the requested digest, and the committed previous report matches its recorded SHA-256.

The existing A2 uninterrupted-continuation reference and checkpoint regressions remain intact. I found no upward layer dependency or engine-invariant violation. The HDF5 provider uses the existing atomic writer.

Both DATAIO claims remain proposed. The pending recorded CPU and device rounds, prerequisite freshness and replacement evidence are excluded from this verdict as directed. The reported host trial is not treated as recorded evidence. I did not build the project or run ctest.

VERDICT: return
