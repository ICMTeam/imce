SUBJECT: 0ff3ab40e3e66b62ad3574f57306ec19d5d93b59e861debf7be2efacdcc3e653

Reviewer: codex (codex exec --sandbox read-only, reasoning effort high; it wrote none of the node). Local paths are shortened to <repo> and <home>.

## Blocking findings

1. **`kernels/phase_space/include/imce/kernels/phase_space/transport.h:244-250` — MidpointMoment can overflow for a representable result.** Take \(N=2^{24}\), \(L=2^{-500}\), and every density and test value equal to \(2^{500}\). All inputs satisfy the numeric domain. The unscaled reduction reaches \(2^{1024}\), returning infinity, although the exact moment is \(2^{500}\). Scale the reduction to prevent intermediate overflow and add this regression case.

2. **`kernels/phase_space/include/imce/kernels/phase_space/transport.h:205-209` — Density has the same intermediate overflow problem.** For one cell and \(2^{25}\) directions, use weights \(2^{500}\), with intensities \(2^{500}\) for the first half and \(-2^{500}\) for the second half. The exact density is zero. The first half overflows the accumulator and the second half cannot recover it. Use overflow-safe accumulation and test cancellation across the overflow threshold.

3. **`kernels/phase_space/tests/transport_test.cc:281-282,449-452` — Spatial error and parity can silently discard NaNs.** Both maximum calculations retain the previous finite maximum when the next difference is NaN. A NaN in a fetched intensity at a non-maximising cell, with the already computed moment intact, can pass both checks. This is weaker than the claim covering every intensity. Assert finiteness of every compared intensity or difference before accumulating either maximum.

4. **`kernels/phase_space/tests/transport_test.cc:764-767` — The empty-weight refusal is masked by a second invalid condition.** Four intensities, zero weights and two cells already violate the layout-size requirement. Removing `directions == 0` from Density would leave this test passing while empty intensities, empty weights and two cells would be accepted and the output overwritten with zeros. Test that latter case with a nonzero output sentinel.

5. **`kernels/phase_space/tests/transport_test.cc:612-631,637-873` — The device refusal tests do not establish the claimed unchanged device memory.** They construct device-labelled views over host arrays, contrary to the `View` precondition in `foundation/runtime/include/imce/foundation/runtime/buffer.h:123-124`. Checking those arrays cannot establish that valid device buffers remain unchanged. `ExpectUnchanged()` also omits the weights, so a rejected layout that modifies a weight escapes detection. In CUDA builds, use actual device buffers and subviews for these refusals, fence and fetch the sentinels, and check all affected arrays. Retain the explicitly described CPU-only unavailable-device probes separately.

6. **`kernels/phase_space/tests/transport_test.cc:475-478` — The CPU-only test does not identify the first failing allocation.** `RunD1` propagates `kUnavailable` from multiple operations. If the first device allocation unexpectedly succeeded and the subsequent copy failed with that code, the test would still pass. Assert the first allocation's outcome directly or expose the failure stage in the test helper to substantiate claim lines 50–51.

7. **`kernels/phase_space/CMakeLists.txt:125-133` — The configuration does not enforce every claimed JSON type.** Replacing the `schemes` array with an object containing keys `"0"` and `"1"` and the same records permits the nested lookups to succeed. The claim says a different JSON type stops configuration. Check that `schemes` is an array before indexing it, or narrow the claim to the entries actually validated.

## Non-blocking observations

- `kernels/phase_space/include/imce/kernels/phase_space/transport.h:122-129,179-184` promises failures before any write more broadly than `ParallelFor` guarantees. Qualify this guarantee for argument and pre-launch refusals. A provider error can be reported after device work has started.
- `research/interfaces/parity-transport.json:31` understates the separation between \(10^{-12}\) and \(10^{-5}\). It is seven orders of magnitude.

## Review coverage

The committed changes stay within the declared outputs and the node's claim record. No existing test was weakened. The D1 reference hashes match, and the independent frozen moment errors give observed orders of approximately 0.988–0.997 for upwind and 1.936–1.986 for Lax-Wendroff, within the proposed bands. The stencil formulas, periodic indexing, layout, reference separation and portable execution interfaces agree with the brief.

This is the first review. There are no previous findings to reconcile. The claim remains proposed and the test and device results were pending at the reviewed commit. I did not build the project or run tests.

VERDICT: return
