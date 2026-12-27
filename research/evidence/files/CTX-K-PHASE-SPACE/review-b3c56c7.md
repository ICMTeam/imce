SUBJECT: 530a27a9f0e2c3a1e1e37a43ebf220c83aab76b58b2a789adf04d357ea89f725

Reviewer: codex (codex exec --sandbox read-only, reasoning effort medium; it wrote none of the node). Local paths are shortened to <repo> and <home>.

## Findings ledger

| Previous finding | State | Assessment |
|---|---|---|
| F1. MidpointMoment intermediate overflow | Withdrawn | The 2026-12-27 lead decision explicitly excludes intermediate overflow from the numerical guarantee. |
| F2. Density intermediate overflow | Withdrawn | The same decision permits unscaled accumulation with an overflowing partial sum. |
| F3. NaNs discarded by maximum calculations | Fixed | Explicit finiteness checks remain at `transport_test.cc:282–284,453–459`. |
| F4. Masked empty-weight refusal | Fixed | `transport_test.cc:815–819` isolates empty weights with empty intensities and nonempty output. |
| F5. Device refusal tests and missing weight checks | Fixed | `transport_test.cc:632–658` retains space-specific buffers and checks all three buffers through fenced fetches. |
| F6. First device allocation failure | Fixed | `transport_test.cc:483–490` independently checks allocation refusal and D1 failure. |
| F7. JSON schemes type | Fixed | `CMakeLists.txt:125–129` retains the array-type and length checks. |
| Provider-error write guarantee | Fixed | `transport.h:125–134,184–190` retains the qualification for provider errors. |
| Parity tolerance explanation | Fixed | `parity-transport.json:31` retains the corrected seven-order comparison. |
| N1. MidpointMoment returns infinity for an exactly zero moment | Fixed | `transport.h:250–256` removes the two-group reduction. The original host counterexample now cancels exactly in the sequential reduction. |
| N2. Density overflows despite a representable exact density | Withdrawn | The current unscaled accumulation reaches \(2^{1024}\) before the negative contributions. This is an intermediate overflow explicitly excluded by the revised rule. |

## New blocking findings

None.

## Non-blocking observations

The two removed overflow regressions exercised guarantees that the lead decision explicitly retired. Their removal is consistent with the revised specification and the node-specific decision recorded in `research/runs/CTX-K-PHASE-SPACE.jsonl:5`. The remaining acceptance checks retain their original tolerances and coverage.

The unscaled implementations can still produce nonfinite results for in-domain inputs when intermediate sums overflow. `transport.h:43–52` and `CLM-PHASE-SPACE-TRANSPORT.yaml:52–55` now disclose this limitation consistently with `docs/OS.md`. The accumulation results do not control indexing or allocation, so these arithmetic failures preserve the documented memory-safety guarantee.

## Review coverage

I reviewed the incremental diff and commit messages from `e2d13be` through `b3c56c7e5b05`, separating the intervening main-branch changes from the node's changes. The node's changes remain within its declared outputs and research records. The review-2 report's SHA-256 matches its evidence record.

A1 retains independent frozen D1 moment references, analytical spatial-error bounds, observed-order checks for both schemes, and CPU/CUDA comparisons for both velocity fields and the moment. The parity interface is unchanged. I found no new layer or engine-invariant violation.

The proposed claim identifies the remote CPU test host and local RTX 3060 consistently with the runner rule. Current test, device and integration evidence remains pending. I did not build the project or run tests.

VERDICT: accept
