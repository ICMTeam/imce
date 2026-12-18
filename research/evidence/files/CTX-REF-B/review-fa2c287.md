SUBJECT: 73c8797a606ccf9ba6a5c70a1e336f73d5029fa2f291ccc22a4d557cc1414298

Reviewer: codex (codex exec --sandbox read-only, reasoning effort high; it wrote none of the node). Local paths are shortened to <repo> and <home>.

**Blocking**

1. `benchmarks/references/B/reference_b.py:410–412`, `research/claims/CLM-REFB-FLUX.yaml:15–16` — The revised claim says the stored allowance equals the recomputed difference. The check independently bounds both by `1e-14` without comparing them. I reproduced a passing check after adding `5e-15` to `u_eps[33]` at ε=1/4 and refreshing the checksums and interface file hashes. The computed solution allowance became `4.996e-15` while the stored allowance remained `1.388e-17`. Require equality between the stored and recomputed allowance dictionaries and add this regression case.

2. `benchmarks/references/B/reference_b.py:426–432`, `research/claims/CLM-REFB-MODEL.yaml:8–9` — The claim promises equality with the effective formulas, but the check permits absolute differences of `1e-17` for `u_0` and `1e-16` for `du_0`. Changing either `u_0(0)` or `du_0(1/2)` from zero to `5e-18` and refreshing hashes passes every check. State the actual tolerances in the claim or enforce equality. This discrepancy predates the revision.

**Previous findings**

Findings 1, 3 and 4 are fixed. Finding 2 is partially fixed. The boundary check and the `1e-14` refinement limit now work directly from stored values, but the new allowance-equality claim remains unsupported.

**Non-blocking**

- `benchmarks/references/B/mutation_test.py:65–66` incorrectly describes the `2e-14` perturbation as within recomputation tolerance. The tightened tolerance rejects it. The mutation still correctly requires `A1-allowance-1/4` to fail.
- Both evidence records have valid source hashes, tested inputs, claim specifications, prerequisite manifests and recording-time subjects. The reference run reproduced its recorded output byte for byte. Temporary-directory creation was denied and the approval request failed, so I replayed all 13 mutations and the baseline in memory. Every failure list matched the recorded evidence.
- Both directory digest checks pass. Change scope, independence, acceptance coverage, layer rules and engine invariants are sound. No test was weakened.

VERDICT: return
