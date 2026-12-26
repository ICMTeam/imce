SUBJECT: 2a7c27c6844da74955f807d31c57ec34b05ffb9deabbe650718bf7896faacd86

Reviewer: codex (codex exec --sandbox read-only, reasoning effort medium; it wrote none of the node). Local paths are shortened to <repo> and <home>.

## Findings ledger

| Previous finding | State | Assessment |
|---|---|---|
| F1 — Per-capability test coverage | Fixed | Inventory and deletion checks remain intact. |
| F1 — CMake test registrations | Fixed | Tokenizer restrictions and failure propagation remain intact. |
| F1 — Make-style variable references | Fixed | Explicit refusal remains tested. |
| F1 — Whitespace and newline handling | Fixed | CRLF normalization and rejection cases remain tested. |
| F2 — Algebra ownership | Fixed | Correct ownership retained. |
| F3 — Backend targets | Fixed | Acceptance-derived checks remain intact. |
| F4 — Split-word coverage | Fixed | Containment check and mutant retained. |
| F5 — Provenance coverage | Fixed | Required findings retained. |
| F6 — Sobol direction numbers | Fixed | Dataset distinction and exclusion retained. |
| F7 — Baseline decision uniqueness | Fixed | Coverage and disjointness remain distinguished. |
| F8 — Provider ownership and FFTW | Fixed | Original module-ownership and FFTW checks remain intact. The subsequent ownership split raises B2 below. |
| N1 — Unclosed CSV file | Fixed | Context manager retained. |
| N2 — Manifest header | Fixed | Multiple capabilities per owner remain permitted. |
| Review 9 finding 4 — Exact-file assertion | Fixed | Files and disjoint directories remain permitted. |
| Review 9 finding 5 — Historical MdeCpp licence | Fixed | Historical findings retained. |
| Review 9 non-blocker — Root provenance filenames | Fixed | Corrected predicate retained. |
| Review 9 non-blocker — Fixture exclusion | Fixed | Test-source fixture retained. |
| Review 13 non-blocker — Direct device wording fixture | Fixed | Direct device wording remains exercised. |
| Review 13 — Separate semantic inventory | Withdrawn | Semantic associations remain assigned to independent review. |
| Review 17 evidence binding | Fixed | Historical discrepancy and binding remain documented. |
| Review 21 non-blocker — Regression attribution | Fixed | Escaped-character examples retain the corrected attribution. |
| Review 25 non-blocker — Regression attribution | Open | Line 284 still names Review 18 instead of Review 21. |

## New blocking findings

### B1 — A1 states an incorrect capability count

`research/claims/CLM-SCOPE2-MANIFEST.yaml:5`, `docs/capabilities.yaml:243–251`

**Failing scenario.** The claim explicitly states that the manifest lists 141 capabilities. Independently parsing the committed YAML gives 141 distinct IDs at `64a6ce9e6674` and **142 distinct IDs** at `fddf526369ba`. The new `foundation.sparse-cusparse` entry accounts for the difference.

The manifest checker computes and reports the current count without comparing it to the claim. A passing test therefore leaves the numerical statement false.

**Fix.** Update the claim to 142 capabilities or remove the incidental fixed count while retaining the inventory guarantees. Record fresh results against the corrected specification and obtain review of the resulting subject.

### B2 — A2 conflates module ownership with provider ownership

`research/claims/CLM-SCOPE2-PORTMAP.yaml:19–30`, `docs/decisions/0016-numerical-providers.md:55,71–74,120–122`, `docs/capabilities.yaml:240–251`, `tests/capabilities/check_providers.py:107–118`

**Failing scenario.** CTX-F-FACTOR explicitly owns `foundation/sparse/cusparse` and its provider parity obligation under `research/contexts/CTX-F-FACTOR.yaml:17,26–32`. The dependency record independently identifies CTX-F-FACTOR as the cuSPARSE consumer. CTX-F-SPARSE owns the underlying IMCE module.

The provider checker nevertheless requires the manifest's `cusparse` declaration to belong to CTX-F-SPARSE. It accepts the committed arrangement and would reject assigning that declaration to the actual provider owner. ADR 0016 additionally assigns parity to the owning node and states that implementation and provider are added in the same node.

Consequently, the claim that providers are named only on capabilities of their owning contexts is false under the recorded division of responsibility. The checker establishes agreement with the outdated ADR assignment.

**Fix.** Distinguish the IMCE module owner from the provider implementation and parity owner in ADR 0016, the manifest, the claim and the checker. Preserve module-ownership validation, validate the separate provider assignment, and add a regression fixture covering the split. This can be done without assigning the underlying `foundation.sparse` module to CTX-F-FACTOR.

## Non-blocking findings

**Regression attribution.** `tests/capabilities/test_check_capabilities.py:284` still references reviews 13, 17 and 18. Replace `18` with `21` for the make-style, NBSP and isolated-CR counterexamples.

## Evidence and scope

The generated brief matches the requested HEAD and subject. I reviewed the incremental history and the node-specific changes within the larger integration diff.

- The new capability's item matches PLAN M0. Its test directory belongs to CTX-F-FACTOR, and its four scalar targets match the explicit provider instantiations.
- The provider tests exercise SpMV, SpMM and triangular solve, including comparisons against independent bounds.
- The narrowed exports follow the recorded lead decision. I found no direct manifest or capability-test dependency in the four consumers' references, existing claim inputs or cited tested paths.
- The previous review report's SHA-256 matches its evidence record.
- Both claims are stale in the generated brief. The concurrent re-verification results are outside this committed subject. Their pending status is not an additional blocking finding.
- No acceptance test was weakened. The node-specific changes remain within declared outputs and research records. I found no new layer or engine-invariant violation.

This was a read-only review. I did not build the project or run CTest.

VERDICT: return
