SUBJECT: ea35214c60b7ca49e88cb8d818c7b8b6ba3efc0b06398372416048cfe2f60d8a

Reviewer: codex (codex exec --sandbox read-only, reasoning effort medium; it wrote none of the node). Local paths are shortened to <repo> and <home>.

## Findings ledger

| Previous finding | State | Assessment |
|---|---|---|
| F1 — Per-capability test coverage | Fixed | Inventory and deletion checks retained. |
| F1 — CMake test registrations | Fixed | Tokenizer restrictions and failure propagation retained. |
| F1 — Make-style variable references | Fixed | Explicit rejection remains tested. |
| F1 — Whitespace and newline handling | Fixed | CRLF normalization and rejection cases retained. |
| F2 — Algebra ownership | Fixed | Correct ownership retained. |
| F3 — Backend targets | Fixed | Acceptance-derived checks remain consistent with the revised contexts. |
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
| Review 30 B2 — Module and provider ownership | Fixed | ADR, manifest, claim and checker retain the distinction. |
| Review 34 B3 — Extension-containment mutant | Fixed | Strict directory containment remains independently tested. |

## New findings

No blocking findings.

### N3 — Remote result commits were batched (non-blocking)

`research/runs/CTX-SCOPE-2.jsonl:52–54`, `docs/OS.md:449–450`

All three runs name `515ab4bba8f2`, and their records were committed together in `337d7e8b47a0`. The operating procedure requires committing records before the next remote run.

This departure does not invalidate these results. The intervening records are bookkeeping, the tested content and claim specifications remained unchanged, and each remote log confirms identical input digests before and after execution.

For subsequent rounds, commit each result before starting the next remote run.

## Acceptance and claim review

**A1 — CLM-SCOPE2-MANIFEST.** Supported.

- The only change to `docs/PLAN.md` is the insertion of section 3.4 at lines 133–143. Section 3.3, including every capability-table entry, is byte-identical.
- `tests/capabilities/check_capabilities.py:88–105` stops reading at the next heading. The new section therefore leaves the inventory unchanged. The existing heading-boundary regression exercises this behavior.
- The five revised acceptance clauses change migration timing or the agreement required with existing code. They preserve capability identities, dimensions, ownership, output paths and backend requirements. In particular, CTX-K-KRYLOV retains its device-resident acceptance requirement.
- The additional CTX-K-GEOMETRY contract changes in the wider incremental history likewise introduce no backend or inventory discrepancy.

**A2 — CLM-SCOPE2-PORTMAP.** Supported.

Section 3.4 changes when existing implementations migrate onto generalisations. It leaves reference dispositions, provenance findings, provider decisions and provider ownership unchanged.

`tests/capabilities/check_port_map_2.py:149–152` enumerates Git objects using the commits obtained from `docs/references.lock`. Consequently, the recorded coverage check uses the pinned trees even independently of the clones' checked-out HEADs.

The provider checker retains its independent provider inventory, default-off requirement, foundation ownership checks, strict extension containment and FFTW release restriction.

## Evidence verification

| Evidence | Recorded result | Assessment |
|---|---|---|
| EVD-SCOPE2-CTEST-43 | All three capability tests passed | Supports A1 and A2 |
| EVD-SCOPE2-MUTANTS-44 | 70 tests passed | Supports A1 |
| EVD-SCOPE2-PORTMAP-45 | Three pinned reference inventories covered and eight providers verified | Supports A2 |

I verified the available raw logs against all three recorded SHA-256 digests and byte counts. Each identifies the remote host, commit `515ab4bba8f2`, successful exit and unchanged input digest. The tested-input hashes agree with the reviewed content, including the executable-bit-aware digest of `docs/references.lock`.

The evidence records name the requested subject and consistent claim specifications. The previous review report also matches its recorded SHA-256.

The new remote-host qualifications are supported by the recorded runs. Both claims are true as stated within their declared scope.

## Scope and lifecycle

None of the four CTX-SCOPE-2 outputs changed since `bacc5711f0bb`. The broader history includes intervening integrated nodes and the separately reviewed CTX-OS repair. The current SCOPE-2 changes are confined to its claims, lifecycle and evidence records.

No test was weakened. Independent expectations remain intact. No layer or engine-invariant violation was introduced.

The generated brief correctly reports both claims as stale pending acceptance of the current subject and resealing. This is expected at the present lifecycle stage.

I performed a read-only incremental review without building the project or running tests.

VERDICT: accept
