SUBJECT: e4fbc5e2aabc681c3e8800df4592bf816e0ce1c83ec6d493d1c6e9652676a5b8

Reviewer: codex (codex exec --sandbox read-only, reasoning effort medium; it wrote none of the node). Local paths are shortened to <repo> and <home>.

## Findings ledger

| Finding | State |
|---|---|
| EVD-RUNTIME-REVIEW-17 | No previous blocking findings. |
| F1 — Device test is weaker than its stated claim | Open — blocking |

## F1 — Device model assertion removed, claim unchanged

`research/claims/CLM-RUNTIME-PARALLEL.yaml:60-62` explicitly states that `imce.foundation.runtime.device` checks for a device named as an RTX 3060.

`foundation/runtime/tests/device_test.cc:27-31` now checks that the name contains `NVIDIA`, compute capability is 8.6 and total memory is positive.

**Failing scenario.** An NVIDIA RTX A6000 with compute capability 8.6 passes every assertion despite its name containing no `RTX 3060`. The test therefore passes without establishing the model-specific assertion its claim describes.

**Fix.** Update the claim to describe the actual NVIDIA name substring, compute capability 8.6, positive memory and CPU-only `kUnavailable` checks. Keep GPU model names in the description of recorded execution environments. The model-independent test itself is consistent with the requested change.

## Non-blocking observations

- The replacement CPU and device evidence and corresponding citation updates are deferred to phase 2 as requested. F1 concerns the present description of what the test checks, independently of evidence freshness.
- A1 still explicitly names the RTX 3060 (`research/contexts/CTX-F-RUNTIME.yaml:19`). Preserve evidence for that requirement or reconcile its wording with the approved hardware scope before replacing the device evidence.
- The parallel computation tests, explicit-copy and host-access checks, and interface checks are unchanged. Commit `b138777` changes only the node-owned device test. No new layer or engine-invariant violation was found.

Reviewed the committed changes, brief, tests and records without building or running ctest.

VERDICT: return
