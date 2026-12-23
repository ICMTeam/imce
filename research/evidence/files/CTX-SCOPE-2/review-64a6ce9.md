SUBJECT: ca64b0d9fe8bc95e2c5de28874f9365a0bb66b2b9ae259a411bff40f7164ac96

Reviewer: codex (codex exec --sandbox read-only, reasoning effort medium; it wrote none of the node). Local paths are shortened to <repo> and <home>.

## Findings ledger

| Previous finding | State | Assessment |
|---|---|---|
| F1 — Per-capability test coverage | Fixed | Inventory and deletion checks remain intact. |
| F1 — CMake test registrations | Fixed | The narrowed tokenizer rejects unsupported constructs and propagates failures to the manifest check. |
| F1 — Make-style variable references | Fixed | The original counterexample now triggers an explicit refusal. |
| F1 — Whitespace and newline handling | Fixed | Raw line endings are preserved, CRLF is normalized, and NBSP and isolated CR are rejected. |
| F2 — Algebra ownership | Fixed | Correct ownership remains unchanged. |
| F3 — Backend targets | Fixed | CUDA and acceptance-derived checks remain intact. |
| F4 — Split-word coverage | Fixed | Containment check and mutant remain intact. |
| F5 — Provenance coverage | Fixed | Required findings remain present. |
| F6 — Sobol direction numbers | Fixed | Dataset distinction and exclusion remain explicit. |
| F7 — Baseline decision uniqueness | Fixed | Coverage and disjointness remain correctly distinguished. |
| F8 — Provider ownership and FFTW | Fixed | Ownership and release restrictions remain checked. |
| N1 — Unclosed CSV file | Fixed | Context manager retained. |
| N2 — Manifest header | Fixed | Multiple capabilities per owner remain permitted. |
| Review 9 finding 4 — Exact-file assertion | Fixed | Files and disjoint directories remain permitted. |
| Review 9 finding 5 — Historical MdeCpp licence | Fixed | Historical findings remain unchanged. |
| Review 9 non-blocker — Root provenance filenames | Fixed | Corrected predicate retained. |
| Review 9 non-blocker — Fixture exclusion | Fixed | Test-source fixture retained. |
| Review 13 non-blocker — Direct device wording fixture | Fixed | Direct device wording remains exercised. |
| Review 13 — Separate semantic inventory | Withdrawn | Semantic associations remain explicitly assigned to independent review. |
| Review 17 evidence binding | Fixed | The immutable discrepancy and correct historical binding are recorded in the run log. Review 21 binds the reviewed content. |
| Review 21 non-blocker — Regression attribution | Fixed | Both escaped-character examples now correctly reference Review 17. |

## Blocking findings

None.

The revised checker rejects the previous lexical counterexamples before counting registrations. Its refusal tests assert specific diagnostics, and its positive fixtures independently establish that supported registrations remain detectable. The change from accepting bracket constructs to explicitly refusing them agrees with the narrowed claim and preserves the acceptance requirement.

## Non-blocking findings

**Regression attribution.** `tests/capabilities/test_check_capabilities.py:284` references reviews 13, 17 and 18. The make-style reference, NBSP and isolated-CR findings came from Review 21. Change `18` to `21` for accurate traceability.

## Evidence and scope

The generated brief matches the requested HEAD and subject. I reviewed the single incremental commit, its message, the committed diff, both claims, the relevant checker and regression tests, and the evidence records.

- All five added evidence-source SHA-256 digests match their records.
- All three new passing records have current tested-input and claim-specification digests, independently checked through the repository's hashing functions.
- The recorded CTest result reports three passes, 141 capabilities and 99 test sources. The separate mutant result reports 67 passes.
- The port-map result identifies all three expected reference pins.
- `research/runs/CTX-SCOPE-2.jsonl:25` correctly documents the historical Review 17 discrepancy against CTEST-14. Review 21's checker and claim digests agree with CTEST-18.

The changes remain within declared outputs and node research records. I found no additional A1 or A2 defect, weakened acceptance check, layer violation or engine-invariant violation.

This was a read-only review. I did not build the project or run CTest.

VERDICT: accept
