SUBJECT: 1ab25ea78c140100ff3aa3f6d47152b90f6846eee681854e288fe760bf42f880

Reviewer: codex (codex exec --sandbox read-only, reasoning effort medium; it wrote none of the node). Local paths are shortened to <repo> and <home>.

## Findings ledger

| Finding | State | Assessment |
|---|---|---|
| Previous A2 lead-record integrity | Fixed | The record digest and source-pair checks remain intact. |
| Previous A3 LGPL header verification | Fixed | The pinned licence-content check remains intact. |
| Previous `_repin` fixture description | Open, non-blocking | The helper still overstates what its mutants isolate. |
| Previous xoshiro provenance pointer | Open, non-blocking | The citation remains in `generic/core/casts.cc:23`, under an existing drop entry. |
| New sparse-reference omission | Open, non-blocking | MdeCpp contains sparse-array implementations despite the new `none` entry. |

## Acceptance and evidence

**A1 passes.** Independently compared the committed table against `modules.csv`. All 33 baseline modules appear exactly once. The six additions are rewrites consistent with lead decision item 10. Their listed paths exist at the locked commits, and MdeCpp’s excluded `random` directory is dropped. The MAP claim changes only the baseline count.

**A2 and A3 pass.** The relevant provenance sections, NOTICE, reference pins, ADR 0001 and checker are unchanged. Both claim statements remain identical. CHECK-11 records zero matching lines and identifiers across 556 files.

**Evidence is sound.** Independently verified CHECK-11’s source digest, all five mode-aware tested-input hashes, the recorded commit’s complete non-research scan manifest, and 71 applied and refused mutants with no recorded failures. No test was weakened. The node’s changes remain within scope, and layer boundaries and engine invariants are unaffected.

## Non-blocking findings

- `docs/port-map.md:159` — Section 4 defines `none` as absence of reference code. MdeCpp at `29ceef4` provides sparse formats and conversions in `generic/array/spmarray.h:14–47` and `spmarray_impl.h`. An explicit drop entry would clarify the existing `generic/array` exclusion. The stated MAP claim covers listed paths and decisions, so this omission does not invalidate it.
- `research/evidence/files/CTX-PORTMAP/check_portmap-10.py:707` — The previously reported fixture-description issue remains unchanged.

I reviewed committed content through `a8d146479d55`, excluding concurrent CTX-DEPS worktree changes. I did not build the project or run ctest.

VERDICT: accept
