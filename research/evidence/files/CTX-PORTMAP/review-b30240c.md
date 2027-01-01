SUBJECT: fb577d84ba194949e50488e56b3c1e74721b5aa8445bdbf6c48710e7c658bfd0

Reviewer: codex (codex exec --sandbox read-only, reasoning effort medium; it wrote none of the node). Local paths are shortened to <repo> and <home>.

## Findings ledger

| Previous finding | State | Assessment |
|---|---|---|
| A2 lead-record integrity | Fixed | Both pinned digests and the source-pair check remain intact. |
| A3 LGPL header verification | Fixed | The checker verifies the licence header at the pinned commit. |
| `_repin` fixture description | Open, non-blocking | The helper still overstates what its mutants isolate. |
| xoshiro provenance pointer | Open, non-blocking | The citation remains in `generic/core/casts.cc:23`, under a drop entry. |
| Sparse-reference omission | Fixed | All five sparse-array headers remain listed as rewrite entries. |

**New finding, non-blocking.** `docs/port-map.md:122–123` says neither LAPACK nor Eigen appears in `docs/dependencies.json`. LAPACK is now an optional provider at `docs/dependencies.json:13`. Update the engineering rationale to distinguish the optional provider from the dropped MdeCpp interface. This does not invalidate any of the three claims.

## Acceptance and evidence

**A1 passes.** The sole registry change adds `foundation.array` to `foundation.io` while retaining `foundation.core`. No module ID or tier changed. Independently confirmed that section 4 contains exactly the 33 distinct baseline modules, with six port and 27 rewrite decisions. Both column commits match the lock, and all 55 asc-cpp and 66 MdeCpp path occurrences exist at their respective pins.

**A2 and A3 remain supported.** The provenance text covered by the claims, NOTICE, reference pins, ADR 0001 and claim specifications are unchanged. The lead record and source match their fixed digests. The changed dependency does not affect either claim.

**Evidence qualification.** The historical checker retrieved from `a2a4ac4^` is byte-identical to the previously reviewed checker. CHECK-12’s archived JSON matches its recorded SHA-256. No new PORTMAP test result is committed at `b30240c8b805`. The brief correctly reports all three claims as stale pending fresh evidence and sealing. This acceptance covers the current review subject and does not certify the pending remote run.

No test was weakened. The registry change belongs to DATAIO, stays within foundation and introduces no engine-invariant violation.

## Remaining non-blocking findings

- Historical `check_portmap-10.py:707` — `_repin` also invalidates the immutable record digest.
- MdeCpp `generic/core/casts.cc:23` — The xoshiro attribution pointer remains undocumented in the provenance inventory.
- `docs/port-map.md:122–123` — The LAPACK dependency statement is outdated.

Reviewed the committed range `9c9aeaa93afa..b30240c8b805`. I did not build the project or run ctest.

VERDICT: accept
