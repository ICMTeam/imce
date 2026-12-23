SUBJECT: a961eb727c5e44e58bbaaf399b5063d7bd57eb8b406e4f9435bd4fd0b84d3774

Reviewer: codex (codex exec --sandbox read-only, reasoning effort medium; it wrote none of the node). Local paths are shortened to <repo> and <home>.

## Findings ledger

| Finding | State | Reason |
|---|---|---|
| Previous review 17 | Fixed | No regression identified. |
| Review 18 B1 — CI-12 unresolved for all three claims | Fixed | CI-22 qualifies as the named successor for all three claims. |
| Review 18 — CI job comment | Open, non-blocking | The comment still incorrectly includes the separate `once` job. |
| Review 18 — GCC-13 cleanup path | Open, non-blocking | The historical command still names the former build directory. |

No new blocking findings.

## B1 verification

All three retirement entries now name `EVD-ARCH-TESTS-CI-22` and explain the replacement of the obsolete workflow configuration.

- `research/claims/CLM-ARCH-CI.yaml:24`
- `research/claims/CLM-ARCH-CONSUMERS.yaml:94`
- `research/claims/CLM-ARCH-INCLUDES.yaml:33`

I evaluated `unresolved_failures()` directly against HEAD and reproduced the requested review subject.

| Claim | Unresolved failures |
|---|---|
| CLM-ARCH-CI | `[]` |
| CLM-ARCH-CONSUMERS | `[]` |
| CLM-ARCH-INCLUDES | `[]` |

CI-22 covers every tested path of CI-12, supports all three claims and matches the current claim specifications, prerequisite exports and tested content.

The workflow checked out `feed27a556a8`. The intervening commits change only research records, so the tested content remains current. The earlier subject stored in the test records is consistent with recording the results before updating the retirement entries.

## Evidence verification

I verified the source SHA-256 digests of CI-12, REVIEW-20, GCC-21 and CI-22. I independently counted the passing tests in both new logs.

| Recorded run | Tests passed | Distinct architecture tests passed |
|---|---:|---:|
| GCC-21 local | 386/386 | 25 |
| CI-22 gcc-debug | 300/300 | 25 |
| CI-22 gcc-release | 300/300 | 25 |
| CI-22 clang-debug | 300/300 | 25 |
| CI-22 clang-release | 300/300 | 25 |
| CI-22 once | 86/86 | 0 |

All four CPU jobs passed the same 25 architecture tests as the local run.

## Acceptance and regression review

| Item | Assessment |
|---|---|
| A1 — Upward includes | Satisfied. The eleven upward fixtures, computed-include rejection, downward control and repository scan remain intact. |
| A2 — External consumers | Satisfied. All four consumers retain independent expected indices, single-public-target linkage and mutation controls. |
| A3 — Milestone CI | Satisfied. The workflow retains the required triggers and CPU matrix. CI-22 demonstrates passing architecture tests in every CPU job. |

The incremental diff remains within the node's research records. No claim statement, executable check, expected value or test was weakened. No layer or engine-invariant regression was introduced.

The existing stale seals and previous review return reported by the brief are expected pending this review's recording and subsequent resealing.

## Non-blocking observations

- `tests/architecture/CMakeLists.txt:17–19` should specify every CPU matrix job.
- `research/evidence/EVD-ARCH-TESTS-GCC-13.yaml:7` retains the historical cleanup discrepancy. Preserve that record. GCC-21 uses the current compiler-specific build directory and makes no clean-build claim.

No project build or test execution was performed.

VERDICT: accept
