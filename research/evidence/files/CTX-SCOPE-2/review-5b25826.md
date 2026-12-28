SUBJECT: a4f75892594071a43e48b4c4dd218facd99a97ca04979e05de8802862cf01b81

Reviewer: codex (codex exec --sandbox read-only, reasoning effort medium; it wrote none of the node). Local paths are shortened to <repo> and <home>.

## Findings ledger

| Previous finding | State | Assessment |
|---|---|---|
| F1 — Per-capability test coverage | Fixed | Inventory and deletion checks retained. |
| F1 — CMake test registrations | Fixed | Tokenizer restrictions and failure propagation retained. |
| F1 — Make-style variable references | Fixed | Explicit rejection retained. |
| F1 — Whitespace and newline handling | Fixed | Normalization and rejection cases retained. |
| F2 — Algebra ownership | Fixed | Correct ownership retained. |
| F3 — Backend targets | Fixed | Acceptance-derived checks retained. |
| F4 — Split-word coverage | Fixed | Containment check and mutant retained. |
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
| Review 13 — Separate semantic inventory | Withdrawn | Semantic associations remain assigned to independent review. |
| Review 17 evidence binding | Fixed | Historical discrepancy and binding remain documented. |
| Review 21 non-blocker — Regression attribution | Fixed | Corrected attribution retained. |
| Review 25 non-blocker — Regression attribution | Fixed | Reviews 13, 17 and 21 remain credited. |
| Review 30 B1 — Incorrect capability count | Fixed | Count-independent guarantees retained. |
| Review 30 B2 — Module and provider ownership | Fixed | Ownership distinction retained. |
| Review 34 B3 — Extension-containment mutant | Fixed | Strict containment remains independently tested. |
| N3 — Remote result commits were batched | Open | Historical procedural departure remains. No further remote run occurred in this increment. Non-blocking. |

## New findings

No blocking findings.

### N4 — Retirement reason could describe the original failure more precisely (non-blocking)

`research/claims/CLM-SCOPE2-MANIFEST.yaml:53–54`  
`research/claims/CLM-SCOPE2-PORTMAP.yaml:48–49`

Both reasons associate the correction with CTEST-35. The contemporaneous record in `research/runs/CTX-SCOPE-2.jsonl:3–4` establishes that the original failure was a recording-script error, corrected before CTEST-2 on December 23.

The historical CTEST-1 text and JUnit sources confirm three passing tests, zero failures and zero skips. Their SHA-256 digests match the evidence record.

For precision, identify CTEST-2 as the first corrected rerun and CTEST-35 as the last passing invocation of the old command. This does not affect the successor's validity.

## Successor assessment

**Naming EVD-SCOPE2-CTEST-43 as the successor is sound for both claims.**

| Requirement | Assessment |
|---|---|
| Later passing result of the same type | Satisfied. Both records are tests, and CTEST-43 passed on December 28. |
| Supports both claims | Satisfied explicitly in the evidence record. |
| Equivalent test selection | Same configure preset, CTest preset and `capabilities` label. |
| Original test coverage | All three original CTest registrations remain unchanged and passed. |
| Tested paths | All five paths named by CTEST-1 are explicitly named by CTEST-43. |
| Current specification and prerequisites | Both claim specifications and prerequisite export digests agree with the reviewed content. |
| Recorded environment | Remote log confirms successful execution and identical input digests before and after the command. |

Removing `--output-junit` changes report generation without changing test selection or assertions. Neither acceptance item requires JUnit generation.

The historical failure concerned interpretation of CTest's summary by the recording script. CTEST-43 independently establishes successful execution through the remote runner's exit status and recorded output.

The retirement meets the rule in `docs/OS.md` and the coverage conditions implemented in `tools/imce_os/ops.py:1267–1324`.

## Acceptance and claim review

**A1 — CLM-SCOPE2-MANIFEST. Supported.** The manifest, checker and mutation tests are unchanged. CTEST-43 confirms the manifest and mutant suites passed. MUTANTS-44 records 70 passing tests.

**A2 — CLM-SCOPE2-PORTMAP. Supported.** CTEST-43 confirms the provider and mutant suites passed. PORTMAP-45 separately establishes coverage of the three pinned reference inventories and verification of all eight providers.

Both claim statements and declared inputs are semantically unchanged. The retirement entries affect the review subject without altering the specifications that the passing test evidence established.

## Evidence and scope

I verified the raw SHA-256 digests and byte counts of CTEST-43, MUTANTS-44 and PORTMAP-45, and the digest of REVIEW-46.

The incremental diff also includes REVIEW-46's report and evidence record, refreshed claim seals, evidence references and run-log entries. All changes are confined to the node's research records.

No output, test, expected value or acceptance item changed. No layer or engine-invariant violation was introduced.

The brief identifies the outstanding independent review of the new subject, as expected at this stage.

I performed this incremental review read-only, without building the project or running tests.

VERDICT: accept
