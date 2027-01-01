SUBJECT: 3ce2dcbfead40b7dc4c5f2eccb5cd4c3eba30d4abf9b1e97de511173e9485b44

Reviewer: codex (codex exec --sandbox read-only, reasoning effort medium; it wrote none of the node). Local paths are shortened to <repo> and <home>.

## Findings ledger

| Finding | State | Reason |
|---|---|---|
| Previous review 17 | Fixed | No regression identified. |
| Review 18 B1 — CI-12 unresolved for all three claims | Open, blocking | The previously valid successor CI-22 is stale following the M1 layer-end changes. |
| Review 18 — CI job comment | Open, non-blocking | The comment still incorrectly includes the separate `once` job. |
| Review 18 — GCC-13 cleanup path | Open, non-blocking | The historical command still names the former build directory. |

No additional blocking findings.

## B1 — CI-12 retirement is invalid on the current content

**Locations**

- `research/claims/CLM-ARCH-CI.yaml:24`
- `research/claims/CLM-ARCH-CONSUMERS.yaml:94`
- `research/claims/CLM-ARCH-INCLUDES.yaml:33`

All three retirement entries name `EVD-ARCH-TESTS-CI-22` as the successor to `EVD-ARCH-TESTS-CI-12`. I verified that CI-22's tested digests no longer match four inputs.

- `.github/workflows/build.yml`
- `CMakeLists.txt`
- `CMakePresets.json`
- `cmake`

I evaluated `unresolved_failures()` directly against HEAD and reproduced the requested review subject.

| Claim | Unresolved failures |
|---|---|
| CLM-ARCH-CI | `EVD-ARCH-TESTS-CI-12` |
| CLM-ARCH-CONSUMERS | `EVD-ARCH-TESTS-CI-12` |
| CLM-ARCH-INCLUDES | `EVD-ARCH-TESTS-CI-12` |

**Failing scenario.** Even after the planned GCC and CI rounds pass and are recorded, all three claims retain an unresolved counterexample while CI-22 remains their named successor. `tools/imce_os/ops.py:1300–1314` requires that specific successor to qualify. The passing BUILD-CI-110 record supports only CTX-BUILD claims.

**Fix.** After CTX-BUILD is re-glued, record the passing workflow result supporting all three architecture claims and covering all nine previously tested paths. Update the three retirement entries and their reasons to name that result. Confirm that all three unresolved-failure lists are empty and obtain independent review of the resulting subject. Preserve the historical evidence.

## Acceptance and regression review

| Item | Assessment |
|---|---|
| A1 — Upward includes | Satisfied by the implementation. All eleven upward fixtures, computed-include rejection, downward control and repository scan remain intact. No upward dependency identified in the changed trees. |
| A2 — External consumers | Satisfied by the implementation. All four consumers retain independent expected indices, umbrella-only includes, single-public-target linkage, Ninja dependency checks and mutation controls. |
| A3 — Milestone CI | Satisfied by the workflow and corroborated by BUILD-CI-110. The milestone triggers, draft exclusion, four CPU jobs and architecture-test selection remain intact. |

The preset split preserves the GCC 15 and Clang 21 compiler selections. All four CPU test presets inherit the exclusion of only `once` and `docs`. The CUDA and sanitizer presets introduce no identified regression in architecture-test selection.

`tests/architecture` and the three claim files are byte-identical to `origin/main`. The incremental claim changes since `71cb01e7ba8d` record the previous review and resealing. No architecture test, expected value or claim statement was weakened. No layer or engine-invariant regression was identified.

## Evidence verification

I verified the SHA-256 digests of all five job logs recorded by `EVD-BUILD-CI-110` and independently counted the architecture tests.

| Recorded job | Distinct `imce.architecture.*` tests passed |
|---|---:|
| gcc-debug | 25 |
| gcc-release | 25 |
| clang-debug | 25 |
| clang-release | 25 |
| once | 0 |

All four CPU jobs passed the same 25 tests. They checked out `ee9ac86`, and the intervening commits through HEAD change only research records.

The pending CTX-BUILD glue and fresh architecture evidence are expected at this stage. B1 requires an additional change to the retirement entries, which changes the review subject.

## Non-blocking observations

- `tests/architecture/CMakeLists.txt:17–19` should specify every CPU matrix job.
- `research/evidence/EVD-ARCH-TESTS-GCC-13.yaml:7` retains the historical cleanup discrepancy. Preserve that record.

No project build or test execution was performed.

VERDICT: return
