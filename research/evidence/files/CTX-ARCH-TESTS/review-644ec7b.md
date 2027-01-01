SUBJECT: e7dbd4953c4ed09a1bba8633ef29335831e694987897ce2a90be6c7dcdc861eb

Reviewer: codex (codex exec --sandbox read-only, reasoning effort medium; it wrote none of the node). Local paths are shortened to <repo> and <home>.

## Findings ledger

| Finding | State | Reason |
|---|---|---|
| Previous review 17 | Fixed | No regression identified. |
| Review 18 B1 — CI-12 retirement, reopened in review 24 | Fixed | CI-23 qualifies as the named successor for all three claims. All three unresolved-failure lists are empty. |
| Review 18 — CI job comment | Open, non-blocking | The comment still incorrectly includes the separate `once` job. |
| Review 18 — GCC-13 cleanup path | Open, non-blocking | The historical command still names the former build directory. |

No new blocking findings.

## B1 — Successor verification

The three retirement entries now name `EVD-ARCH-TESTS-CI-23`.

- `research/claims/CLM-ARCH-CI.yaml:24`
- `research/claims/CLM-ARCH-CONSUMERS.yaml:94`
- `research/claims/CLM-ARCH-INCLUDES.yaml:33`

I verified that CI-23 is a later passing result of the same evidence type, supports all three claims, covers all nine paths tested by CI-12, and matches the current tested content, claim specifications and prerequisite exports.

The replacement workflow preserves the GCC 15 and Clang 21 Debug and Release configurations, including warnings as errors. The separate `once` job covers the checks excluded from the CPU presets. The successor satisfies the recorded replacement rule.

I evaluated `unresolved_failures()` directly against HEAD.

| Claim | Unresolved failures |
|---|---|
| CLM-ARCH-CI | None |
| CLM-ARCH-CONSUMERS | None |
| CLM-ARCH-INCLUDES | None |

The historical CI-12 evidence remains preserved. I also recovered its migrated source from Git history and verified its recorded SHA-256 digest.

## Evidence verification

I independently verified the recorded byte sizes and SHA-256 digests of the CI-23, GCC-DEBUG-25 and CLANG-DEBUG-25 logs.

| Recorded run | Architecture tests passed | Total tests passed |
|---|---:|---:|
| CI gcc-debug | 25 | 492/492 |
| CI gcc-release | 25 | 492/492 |
| CI clang-debug | 25 | 492/492 |
| CI clang-release | 25 | 492/492 |
| CI once | 0 | 123/123 |
| Host GCC Debug | 25 | 492/492 |
| Host Clang Debug | 25 | 492/492 |

All six CPU runs passed the same 25 distinct architecture tests.

The CI log identifies checkout `9b86a47`, while the evidence record names recording commit `5bdb9e0`. The Clang host log identifies checkout `5bdb9e0`, while its record names `3fa8299`. The intervening changes affect only research records. All tested digests match HEAD.

CLANG-DEBUG-25 is already recorded at the reviewed HEAD, although the three evidence lists currently cite only CI-23 and GCC-DEBUG-25. The remaining evidence-list updates and resealing are pending lifecycle steps.

## Acceptance and regression review

| Item | Assessment |
|---|---|
| A1 — Upward includes | Satisfied. Eleven upward fixtures, computed-include rejection, downward control and repository scan remain intact. |
| A2 — External consumers | Satisfied. Four consumers retain independent expected indices, umbrella-only includes, single-public-target linkage, dependency checks and mutation controls. |
| A3 — Milestone CI | Satisfied. Workflow triggers, draft exclusion, compiler matrix and test selection remain intact. CI-23 corroborates execution. |

The incremental diff leaves `tests/architecture` and all three claim statements unchanged. The foundation prototype change affects usage comments only. The package-test changes belong to CTX-F-PACKAGE and introduce no identified architecture regression.

No test weakening, unauthorized architecture output change, upward dependency or engine-invariant regression was identified.

## Non-blocking observations

- `tests/architecture/CMakeLists.txt:17–19` should specify every CPU matrix job.
- `research/evidence/EVD-ARCH-TESTS-GCC-13.yaml:7` retains the historical cleanup discrepancy. Preserve the immutable record.

No project build or test execution was performed.

VERDICT: accept
