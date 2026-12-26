SUBJECT: 1cabba59f8300e0259bb65c1691d4c664ee3426f9b2529026466d9455e0759b6

Reviewer: codex (codex exec --sandbox read-only, reasoning effort medium; it wrote none of the node). Local paths are shortened to <repo> and <home>.

## Findings ledger

| Previous finding | State | Assessment |
|---|---|---|
| F1 — Per-capability test coverage | Fixed | Inventory and deletion checks retained. |
| F1 — CMake test registrations | Fixed | Tokenizer restrictions and failure propagation retained. |
| F1 — Make-style variable references | Fixed | Explicit rejection remains tested. |
| F1 — Whitespace and newline handling | Fixed | CRLF normalization and rejection cases retained. |
| F2 — Algebra ownership | Fixed | Correct ownership retained. |
| F3 — Backend targets | Fixed | Acceptance-derived checks retained. |
| F4 — Split-word coverage | Fixed | Containment check and mutant retained. |
| F5 — Provenance coverage | Fixed | Required findings retained. |
| F6 — Sobol direction numbers | Fixed | Dataset distinction and exclusion retained. |
| F7 — Baseline decision uniqueness | Fixed | Coverage and disjointness remain distinguished. |
| F8 — Provider ownership and FFTW | Fixed | Extension validation and FFTW restriction retained. |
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
| Review 30 B1 — Incorrect capability count | Fixed | Count-independent inventory guarantees retained. |
| Review 30 B2 — Module and provider ownership | Fixed | ADR, manifest, claim and checker distinguish the two owners. |
| Review 34 B3 — Extension-containment mutant | Fixed | The revised fixture isolates strict directory containment and detects a missing separator. |

## New findings

No blocking or non-blocking findings.

## Verification of B3

`tests/capabilities/test_check_providers.py:107–113` now changes only the temporary CTX-F-FACTOR output from `foundation/sparse/cusparse` to `foundation/sparse-other/cusparse`.

I independently traced the revised fixture through `tests/capabilities/check_providers.py:86–100,128–131`.

- CTX-F-FACTOR remains the ADR owner and retains CTX-F-SPARSE as a direct input.
- CTX-F-SPARSE builds `foundation.sparse` and declares `foundation/sparse` as an output.
- The generator therefore reaches the containment predicate. Neither modified owner output lies inside either output of CTX-F-SPARSE.
- The expected diagnostic identifies the correct provider, owner and module.
- Replacing `p.startswith(q + "/")` with `p.startswith(q)` would accept the sibling directory, suppress the expected diagnostic and fail the regression test.

The adjacent missing-input mutant remains intact. The two tests now exercise distinct necessary conditions. The expected diagnostic is independently specified.

## Evidence and scope

- The generated brief matches commit `bacc5711f0bb` and the requested review subject.
- The incremental diff contains one test correction and the node's evidence and run records. All changes are within permitted scope.
- Evidence 31–34 identifies the preceding commit `23c1fdeaf47f` and its review subject. The committed review report's SHA-256 matches EVD-SCOPE2-REVIEW-34.
- A1 and A2 retain their acceptance coverage. No test was weakened. No layer or engine-invariant violation was introduced.
- Both claims remain stale in the generated brief. Fresh passing evidence and sealing remain necessary before gluing. Concurrent results outside the reviewed commit are excluded from this judgment.

This was a read-only incremental review. I did not build the project or run tests.

VERDICT: accept
