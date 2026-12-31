SUBJECT: fa228a4fb5007062b677198b177c982e22f26f8aa760a8979fcab67ea2495fe2

Reviewer: codex (codex exec --sandbox read-only, reasoning effort high; it wrote none of the node). Local paths are shortened to <repo> and <home>.

## Blocking findings

1. **A1 — A failed append can erase previously committed frames.** `foundation/io/data/src/append_stream.cc:215–230`. Create stream A, open stream B on the same file, and successfully append a frame through A. Then append through B with the file-size limit set 20 bytes above the current file size. B rolls back to its cached `length_` of 16, erasing A's completed frame. This requires only one process and one thread, satisfying `append_stream.h:45–46`. Check the descriptor's current length before writing and reject stale handles, or refresh their validated state. Add a two-handle regression test that compares the surviving bytes.

2. **A1 — The Matrix Market writer produces files its reader refuses.** `foundation/io/data/src/matrix_market.cc:212–216,353–365`. A general 1×1 coordinate matrix with two entries at `(0,0)` and values `{1,2}` satisfies the documented index and vector requirements. Repeated positions are explicitly permitted by `matrix_market.h:69–72`. Formatting succeeds, but parsing the resulting `1 1 2` size line returns `kShape`. The symmetric form has the same problem. Apply the documented entry-count restriction consistently to the writer and reader, and test both forms.

3. **A1 — Valid empty datasets depend on extent order.** `foundation/io/data/src/container.cc:38–48` and `foundation/io/data/src/decode.cc:150–165`. Extents `{2147483649,2147483648,0}` have product zero and require an empty payload. The first two extents have a representable product slightly above `2^62`, so both implementations reject the dataset before seeing the zero. Moving the zero first succeeds. No machine integer overflow occurs. Validate all extents and account for zero before enforcing the product limit. Test construction, encoding, decoding and value extraction with the zero in different positions.

4. **A1 — The atomic-write claim includes append streams.** `research/claims/CLM-DATAIO-FILES.yaml:5–14` and `foundation/io/data/src/append_stream.cc:148–163,215–225`. The claim gives every listed file the temporary-file, rename and directory-flush guarantee. Stream creation writes directly to the destination and appends write directly in two stages. A reader can observe an incomplete frame, as the stream header itself acknowledges. Restrict the atomic-replacement guarantee to whole-file writers and state the actual append and rollback guarantees separately.

5. **A1 — The rejected-frame test does not establish that nothing was written.** `foundation/io/data/tests/append_stream_test.cc:246–255`. The test captures `after` only after `Append(invalid)` returns. An implementation that writes a length prefix before returning `kInvalidArgument` would pass. Capture the bytes before the rejected call, compare immediately afterwards and after closing, and verify that the stream remains readable.

6. **A1 — The append layout and reopening checks use the encoder under test as their reference.** `foundation/io/data/tests/append_stream_test.cc:56–63,91–94,121–135`. A defect that consistently drops the `x` dataset from collection frames can affect both the recorded frame and the expected encoding, leaving these comparisons equal. The cut positions also derive from the production encoder. Build representative frame images independently with `ImageBuilder`, calculate their lengths from those images, and compare the decoded attributes, extents and payloads directly against the original values.

7. **A1 — The claim of isolated, exhaustive refusal tests exceeds the checks.** `research/claims/CLM-DATAIO-FILES.yaml:20–24`.

   - `foundation/io/data/tests/container_test.cc:769–785` never exercises `DatasetValues` with excessive rank or overflowing element count. A change that propagates `kOverflow` instead of its documented `kShape` would pass. The negative-extent case also retains the previously shortened payload.
   - `foundation/io/data/tests/container_test.cc:668–673,699–709` creates 65,536 sections by adding invalid unnamed sections, and the rank-nine case changes the expected element count while retaining the old payload. These are multiple-defect fixtures.
   - `foundation/io/data/tests/matrix_market_test.cc:283–287` changes a coordinate matrix to symmetric array storage while retaining index vectors and the wrong number of array values.
   - `foundation/io/data/tests/append_stream_test.cc:103–118,130–219` does not exercise the documented changed-size refusal of `OpenAppendStream` or the failed header-write cleanup of `CreateAppendStream`.

   Add the missing cases, construct otherwise valid fixtures for each independently isolatable condition, and narrow the universal claim for conditions that cannot be exercised in the stated environment.

8. **A1 — The invalid-path test observes the wrong directory.** `foundation/io/data/tests/container_test.cc:823–829`. The embedded-NUL path is relative to the test process's working directory, whereas the no-creation assertion examines `TemporaryDirectory`. An implementation creating `a` in the working directory before returning `kInvalidArgument` passes. Construct the embedded-NUL path inside the temporary directory and verify its entries and existing contents after the call.

9. **A1 — Four-component VTK output has no successful test.** `foundation/io/data/tests/vtk_test.cc:28–30,88–116,191–198`. The successful fixtures cover one, two and three components. Reducing `kMaximumComponents` to three would satisfy every existing check while violating the claimed range. Add independent expected text for a four-component field and exercise the successful unstructured `WriteVtkFile` path, currently tested only on refusal.

10. **A2 — The checkpoint preservation check is weaker than its claim.** `foundation/io/data/tests/data_files_test.cc:471–477`. A rejected write that replaces the earlier checkpoint with a different valid checkpoint containing one dataset passes. Capture the complete earlier file before the rejected write and compare it byte for byte afterwards. Qualify the claim at `research/claims/CLM-DATAIO-CHECKPOINT.yaml:17–18` as applying to pre-rename refusals, since directory-flush failure is explicitly reported after replacement.

11. **A1 — The committed HDF5 acceptance and provider decision remain inconsistent with the reported deferral.** `research/contexts/CTX-F-DATAIO.yaml:17–19`, `docs/decisions/0016-numerical-providers.md:58–62,127–129`, and `foundation/io/data/CMakeLists.txt:28–35`. Enabling the option always fails, even where HDF5 is available. The accepted ADR assigns this node the provider and parity test. The proposed claim accurately discloses the omission, but the committed acceptance still assigns optional HDF5 here. Reflect the reported lead decision in the governing scope and provider ownership, with a test of the intended configuration refusal, or deliver the assigned provider and parity test.

## Non-blocking observations

- `foundation/io/data/include/imce/foundation/io/data/container.h:57` introduces a dependency on `foundation.array`, while `docs/architecture/modules.csv:6` lists only `foundation.core` for `foundation.io`. The context explicitly takes `CTX-F-SCALARS` as an input. Reconcile the module metadata. I found no upward layer dependency or engine-invariant violation.
- `foundation/io/data/include/imce/foundation/io/data/matrix_market.h:18–23` omits the accepted trailing-point form `+4.` exercised at `tests/matrix_market_test.cc:71`. Clarify the grammar. Also document the array product limit enforced at `src/matrix_market.cc:220`.
- `foundation/io/data/tests/data_files_test.cc:376–393` says restoration rejects missing datasets but only requires the random state. Require the `u` dataset as well. The existing bitwise comparison still detects its loss in the restart experiment.
- The CSV sample comprises 200,000 random finite doubles and six explicit special values. Clarify that count in `CLM-DATAIO-FILES.yaml:41–42`.

## Review scope

Reviewed the complete committed diff from `2f3bd7e0814c` through `2134bf4eb3f0`. All 30 added files are within the declared output or this node's research records. I found no weakened existing test. The uninterrupted simulation provides an independent continuation reference for A2.

Both claims remain proposed with empty evidence lists. No recorded test round exists to assess. I did not build the project or run ctest.

VERDICT: return
