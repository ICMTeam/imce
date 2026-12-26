SUBJECT: 4dfbf383ffc32974dd228130c36b3bc745aa8814ef492dce5da409e2d38d3f66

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
| F8 — Provider ownership and FFTW | Fixed | Module validation accommodates extensions. FFTW restriction retained. |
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
| Review 25 non-blocker — Regression attribution | Fixed | Line 284 now names reviews 13, 17 and 21. |
| Review 30 B1 — Incorrect capability count | Fixed | The incidental count was removed. All inventory guarantees remain. |
| Review 30 B2 — Module and provider ownership | Fixed | ADR 0016, the manifest, the claim and the checker now distinguish the two owners. The new regression test has a separate defect below. |

## New blocking finding

### B3 — The extension-containment mutant does not exercise containment

`tests/capabilities/test_check_providers.py:107–112`, `tests/capabilities/check_providers.py:96–100`

**Failing scenario.** `test_extension_must_lie_in_the_module` substitutes CTX-F-BLAS23 as the cuSPARSE provider owner. Its stated purpose is to exercise rejection of an output outside the sparse module.

I independently traced the committed context graph. CTX-F-BLAS23 has no transitive input that builds `foundation.sparse`. CTX-F-SPARSE is the sole builder of that module.

Consequently, the generator in `extends()` eliminates every candidate at line 99 before evaluating the path-containment expression at line 98. The test receives its expected diagnostic even if the containment predicate is replaced with `True`. It exercises the missing-input condition already covered by the following mutant.

The existing OpenMP mutant exercises a non-nested output with an upstream module builder, providing some independent coverage. The newly added cuSPARSE test nevertheless does not test the condition it explicitly claims to exercise.

**Fix.** Keep CTX-F-FACTOR as the ADR owner and retain CTX-F-SPARSE in its inputs. In the temporary context fixture, replace `foundation/sparse/cusparse` with `foundation/sparse-other/cusparse`. Require the existing `cuSPARSE: node CTX-F-FACTOR does not build foundation.sparse` diagnostic. This isolates containment and also detects a path-prefix comparison that omits the directory separator.

## Non-blocking findings

None additional.

## Evidence and scope

- The generated brief matches the requested HEAD and subject.
- The manifest contains 142 capability entries. Removing the fixed count resolves B1 without weakening A1.
- CTX-F-FACTOR's A3, its declared output, the dependency record and the committed parity-test sources support the revised cuSPARSE assignment. CTX-F-SPARSE retains the underlying module.
- The extension predicate itself correctly requires strict path containment under a transitive input that builds the named module.
- Evidence 27–30 records the preceding subject at `fddf526369ba`. The previous review report's SHA-256 matches its evidence record.
- Both claims remain stale in the generated brief. Concurrent re-verification results outside the requested committed subject are excluded from this judgment.
- Existing acceptance tests remain intact. Changes are confined to declared outputs and the node's research records. I found no new layer or engine-invariant violation.

This was a read-only incremental review. I did not build the project or run CTest.

VERDICT: return
