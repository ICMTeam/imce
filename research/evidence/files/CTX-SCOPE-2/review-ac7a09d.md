SUBJECT: 8ee5e3a3c2dd01b9ad35cb757b583ad81e003c132c70bdbe0a91276c1b7dffa6

Reviewer: codex (codex exec --sandbox read-only, reasoning effort medium; it wrote none of the node). Local paths are shortened to <repo> and <home>.

## Findings ledger

| Previous finding | State | Assessment |
|---|---|---|
| F1 — Per-capability test coverage | Fixed | Inventory and deletion checks retained. |
| F1 — CMake test registrations | Fixed | Tokenizer restrictions and failure propagation retained. |
| F1 — Make-style variable references | Fixed | Explicit rejection retained. |
| F1 — Whitespace and newline handling | Fixed | Normalization and rejection cases retained. |
| F2 — Algebra ownership | Fixed | Separate test assignments retained. |
| F3 — Backend targets | Fixed | Acceptance-derived checks retained. |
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
| N3 — Remote result commits were batched | Open | Historical procedural departure remains non-blocking. The three current results were committed separately. |
| N4 — Retirement reason precision | Fixed | Both revised reasons remove the inaccurate historical attribution and correctly describe the successor command. |

## New findings

**Blocking findings:** None.

**Non-blocking finding N5 — Previous review commit attribution.**

`research/evidence/EVD-SCOPE2-REVIEW-48.yaml:6` records `c9f0e8e6a192`, while the attached report at `research/evidence/files/CTX-SCOPE-2/review-068625c.md:43–45` explicitly identifies its reviewed HEAD as `068625cea752`.

A reader reconstructing the previous review from the evidence metadata alone could infer that it examined intervening changes. The node's outputs, context and claim specifications remained unchanged between those commits, and the report and evidence agree on the subject digest. The discrepancy therefore does not invalidate the reviewed content.

Preserve the immutable evidence and document the distinction between the reviewed commit and recording HEAD in the run log.

## Incremental assessment

I reviewed `git diff c9f0e8e6a192..ac7a09d6c755`, the commit message, the generated brief, both claim specifications, the capability checkers, mutation tests, evidence records and available raw results.

The brief identifies the requested subject at HEAD `ac7a09d6c755`.

The increment changes five research files. Both acceptance items, both claim statements, declared inputs and all four node outputs are unchanged.

### Retirement verification

Both claims retire EVD-SCOPE2-CTEST-1 through EVD-SCOPE2-CTEST-44.

| Property | CTEST-1 | CTEST-44 |
|---|---|---|
| Verdict | Fail | Pass |
| Type | Test | Test |
| Configuration | No explicit config, `gcc-debug` preset | `gcc-15`, `gcc-debug` preset |
| Compiler and build type | GCC 15 Debug | GCC 15 Debug |
| Test selection | `-L capabilities` | `-L capabilities` |
| Tests executed | Manifest, providers, mutants | Manifest, providers, mutants |
| Tested node outputs | All four | All four |
| Additional tested path | `docs/PLAN.md` | None |

The retirement is sound for both claims.

- The historical preset and current preset select the same compiler family and build type. The current remote log confirms GNU 15.2.0.
- The successor performs a fresh configure, offline dependency resolution and a full build before running the same labelled suite. Parallelism changes scheduling. `--no-tests=error` strengthens failure detection. Removing `--output-junit` changes report production only.
- The archived CTEST-1 text and XML match their recorded SHA-256 digests. The text confirms that all three tests passed. The failure arose from the recording script's summary-pattern mismatch, documented in `research/runs/CTX-SCOPE-2.jsonl:3–4`.
- The successor covers every failed tested path within either claim's declared scope. `docs/PLAN.md` is a context reference outside the declared claim inputs and node outputs. Its omission from the successor's tested-input list is permitted by `docs/OS.md:154–170`. The manifest checker still reads it at `tests/capabilities/check_capabilities.py:250`.
- The successor supports both claims and carries their current specification hashes and prerequisite export digests.

CTEST-1 is the only failing non-review result for this node. Both retirement entries account for it.

### A1 — CLM-SCOPE2-MANIFEST

**Supported.**

EVD-SCOPE2-CTEST-44 records passing executions of the repository manifest checker and mutation suite. EVD-SCOPE2-MUTANTS-45 independently records successful discovery and execution of all 70 mutation-suite tests.

The retained tests exercise missing capability assignments, missing test files, unlisted implementations, malformed CMake registrations, incomplete plan coverage and backend requirements. Their expected outcomes remain independently specified.

CTX-F-CORE became glued after the recorded capability run. I checked the resulting additional manifest obligation against the committed tree. `docs/capabilities.yaml:124–132` assigns `foundation.types-status` to its owner's `foundation/core` directory, which contains the type, status and result test sources. The lifecycle transition introduces no uncovered capability.

### A2 — CLM-SCOPE2-PORTMAP

**Supported.**

EVD-SCOPE2-PORTMAP-46 executes the port-map checker against the reference clones and the provider checker against the repository. Its raw output confirms complete reference coverage, disjoint second-map paths and agreement on eight optional providers.

EVD-SCOPE2-CTEST-44 additionally records the passing provider and mutation tests. EVD-SCOPE2-MUTANTS-45 covers the independent negative fixtures for reference coverage, provenance, provider ownership, extension containment and FFTW release restrictions.

The claim preserves the distinction between the provider decision and the implementation and parity evidence owed by each provider's owning context.

## Evidence integrity and scope

I verified the SHA-256 digests of all three current remote logs and the attached REVIEW-48 report against their evidence records. The remote logs record successful exits and matching before-and-after input digests.

The three passing results share the current tested-output hashes, claim specifications and prerequisite export digests. Both claims cite passing records appropriate to their statements.

The previous accepting review retains its earlier subject. The revised retirement mappings change the review subject, explaining the brief's pending independent review and stale seals. Fresh sealing and glue remain subsequent lifecycle work.

The increment stays within the node's research records. No test was weakened, and no layer rule or engine invariant was violated.

I performed this independent review read-only, without building the project or running tests.

VERDICT: accept
