SUBJECT: 22caa2adc0c9175ab695fcce1eb30a224d3668d9cfeb68ca04701e8f0b82aead

Reviewer: codex (codex exec --sandbox read-only, reasoning effort medium; it wrote none of the node). Local paths are shortened to <repo> and <home>.

## Findings ledger

| Previous finding | State | Assessment |
|---|---|---|
| F1 — Per-capability test coverage | Fixed | Inventory and deletion checks retained. |
| F1 — CMake test registrations | Fixed | Tokenizer restrictions and failure propagation retained. |
| F1 — Make-style variable references | Fixed | Explicit rejection retained. |
| F1 — Whitespace and newline handling | Fixed | Normalization and rejection cases retained. |
| F2 — Algebra ownership | Fixed | Separate test assignments retained. |
| F3 — Backend targets | Fixed | Acceptance-derived checks remain consistent with the changed contexts. |
| F4 — Split-word coverage | Fixed | Single-occurrence containment and mutant retained. |
| F5 — Provenance coverage | Fixed | Required findings retained. |
| F6 — Sobol direction numbers | Fixed | Dataset distinction and exclusion retained. |
| F7 — Baseline decision uniqueness | Fixed | Coverage and disjointness remain distinguished. |
| F8 — Provider ownership and FFTW | Fixed | Extension validation and release restriction retained. |
| N1 — Unclosed CSV file | Fixed | Context manager retained. |
| N2 — Manifest header | Fixed | Multiple capabilities per owner remain permitted. |
| Review 9 finding 4 — Exact-file assertion | Fixed | Files and disjoint directories remain permitted. |
| Review 9 finding 5 — Historical MdeCpp licence | Fixed | Historical findings retained. |
| Review 9 non-blocker — Root provenance filenames | Fixed | Corrected predicate retained. |
| Review 9 non-blocker — Fixture exclusion | Fixed | Test-source fixture retained. |
| Review 13 non-blocker — Direct device wording fixture | Fixed | Direct device wording remains exercised. |
| Review 13 — Separate semantic inventory | Withdrawn | Semantic associations remain explicitly assigned to independent review. |
| Review 17 evidence binding | Fixed | Historical discrepancy and binding remain documented. |
| Review 21 non-blocker — Regression attribution | Fixed | Corrected attribution retained. |
| Review 25 non-blocker — Regression attribution | Fixed | Reviews 13, 17 and 21 remain credited. |
| Review 30 B1 — Incorrect capability count | Fixed | Count-independent guarantees retained. |
| Review 30 B2 — Module and provider ownership | Fixed | Ownership distinction retained. |
| Review 34 B3 — Extension-containment mutant | Fixed | Strict containment remains independently tested. |
| N3 — Remote result commits were batched | Open | Historical procedural departure remains non-blocking. No new SCOPE-2 test result was recorded in this increment. |
| N4 — Retirement reason precision | Open | Both retirement reasons retain the historical wording. Non-blocking. |

## New findings

No new blocking or non-blocking findings.

## Incremental assessment

I reviewed the committed range `5b2582684b5c..068625cea752`, its commit messages, the current context brief, both claim specifications, the capability checkers, mutation tests and relevant evidence records.

The brief identifies the requested subject at HEAD `068625cea752`.

All four declared outputs of CTX-SCOPE-2 are unchanged. Both acceptance items and both claim statements are unchanged.

The material changes relevant to this review are the migration wording in `docs/PLAN.md`, the added dependency of `foundation.io` in `docs/architecture/modules.csv`, the surrounding contexts and their newly implemented tests, and the previous review's recording and subsequent reopening.

### A1 — CLM-SCOPE2-MANIFEST

**Supported by the current content.**

The revised paragraph in PLAN section 3.3 changes migration responsibility and timing. The capability table itself is unchanged. Section 3.4 records the callers-only decision and deferred migrations without adding a capability to that table.

The manifest checker continues to enforce verbatim item membership, complete word coverage, ownership, backend declarations, disjoint test assignments and test-source coverage.

I checked the changed context declarations and new test directories against the manifest. The added CUDA acceptance in CTX-BUILD agrees with its existing CUDA backend declaration. The revised device wording in CTX-EXEC-MODEL and CTX-F-RUNTIME preserves their device requirements.

The new configuration, data I/O, profiling, algebra, mesh, optimisation, space and package tests have corresponding manifest assignments. The package CMake registrations remain within the supported tokenizer subset.

The mutation tests retain independent expected outcomes for missing tests, unlisted implementations, malformed registrations, incomplete plan coverage and incorrect backend declarations. No assertion was weakened in this node.

### A2 — CLM-SCOPE2-PORTMAP

**Supported by the current content.**

The reference pins, baseline port map, second port map, provenance findings and ADR 0016 are unchanged.

The change in `docs/architecture/modules.csv:6` adds `foundation.array` to the dependencies of `foundation.io`. Its module identity, layer and provider ownership remain unchanged. The provider checker reads the module identifiers, so the added dependency preserves the property it checks.

The new HDF5 implementation agrees with ADR 0016 and the manifest. CTX-F-DATAIO owns `foundation/io/data`, the HDF5 option defaults to OFF, and its dependency discovery and linking are conditional. The native IMCE formats remain available independently.

The provider ownership and extension checks remain applicable, including the separate tests for strict containment, prerequisite ownership and incorrect provider assignment. The reference coverage and provenance mutants are unchanged.

## Evidence and scope

The SHA-256 digest of `research/evidence/files/CTX-SCOPE-2/review-5b25826.md` matches EVD-SCOPE2-REVIEW-47. Its recorded commit, subject and supported claims agree with the previous review.

The historical CTEST-1 retirement remains sound. N4 could still be resolved by identifying CTEST-2 as the first corrected rerun and CTEST-35 as the last passing invocation of the old command, consistent with `research/runs/CTX-SCOPE-2.jsonl:3–4`.

The previous seals and glue describe the earlier content. The reopening is recorded, and the brief correctly reports stale claims and pending re-verification. Fresh remote results remain outstanding under the specified review sequence. Their absence is not a finding.

The node-specific changes are confined to its research records. The surrounding changes belong to the approved M1 layer-end round. I found no violation of the layer rules or engine invariants attributable to this node.

I performed this independent review read-only, without building the project or running tests.

VERDICT: accept
