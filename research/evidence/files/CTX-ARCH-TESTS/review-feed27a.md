SUBJECT: 533e74fdcfc9ef08861913b5ff277b7fcab51db6a3841eba125fe11aadb53153

Reviewer: codex (codex exec --sandbox read-only, reasoning effort medium; it wrote none of the node). Local paths are shortened to <repo> and <home>.

## Findings ledger

| Finding | State | Reason |
|---|---|---|
| Previous review 17 | Fixed | No regression identified. |
| Review 18 B1 — CI-12 unresolved for all three claims | Open, blocking | The named successor CI-14 is stale following the CTX-BUILD changes. |
| Review 18 — CI job comment | Open, non-blocking | The comment still incorrectly includes the separate `once` job. |
| Review 18 — GCC-13 cleanup path | Open, non-blocking | The historical command still names the former build directory. |

No additional blocking findings.

## B1 — CI-12 retirement is invalid on the current content

**Locations**

- `research/claims/CLM-ARCH-CI.yaml:24`
- `research/claims/CLM-ARCH-CONSUMERS.yaml:94`
- `research/claims/CLM-ARCH-INCLUDES.yaml:33`

Each claim explicitly names `EVD-ARCH-TESTS-CI-14` as the successor to `EVD-ARCH-TESTS-CI-12`. That successor tested earlier versions of both changed inputs.

| Input | CI-14 digest prefix | Current digest prefix |
|---|---|---|
| `CMakeLists.txt` | `2d0ed271edd1` | `9de383214dcf` |
| `cmake` | `7785a511c8f4` | `266f9e062887` |

I evaluated `unresolved_failures()` directly against the reviewed state and reproduced the requested review subject.

| Claim | Unresolved failures |
|---|---|
| CLM-ARCH-CI | `EVD-ARCH-TESTS-CI-12` |
| CLM-ARCH-CONSUMERS | `EVD-ARCH-TESTS-CI-12` |
| CLM-ARCH-INCLUDES | `EVD-ARCH-TESTS-CI-12` |

**Failing scenario.** Even if the new local run and workflow run 51412519735 pass and are recorded, all three claims retain an unresolved counterexample while CI-14 remains their named successor. `tools/imce_os/ops.py:1158–1166` explicitly requires the named successor to qualify. An ordinary passing rerun cannot replace it implicitly.

**Fix.** Record the new passing workflow result against the current content, supporting all three claims and covering the required tested paths. Update each retirement entry and its reason to name that result. Confirm that all three unresolved-failure lists are empty and obtain independent review of the resulting subject. Preserve the historical evidence.

## Acceptance and regression review

| Item | Assessment |
|---|---|
| A1 — Upward includes | The eleven fixtures, computed-include rejection, downward control and repository scan remain intact. The new foundation modules introduce no identified upward dependency. |
| A2 — External consumers | All four consumers retain independent expected indices, single-public-target linkage, umbrella-only includes and the existing mutation controls. The tidy configuration is outside their `BUILD_TESTING=OFF` path. |
| A3 — Milestone CI | The workflow and presets are unchanged. The four CPU jobs retain the architecture tests, and their exclusion filters still apply only to `once` and `docs`. Fresh evidence from this node's branch remains to be recorded. |

The CTX-BUILD change adds tidy concurrency validation and a separate `once` test. The root CMake change is explanatory commentary. Neither change weakens the architecture checks.

I verified the source hashes of BUILD-CI-109, ARCH-TESTS-CI-14, GCC-13 and REVIEW-19. BUILD-CI-109 provides corroborating evidence for the changed build configuration.

| Recorded BUILD-CI-109 job | Distinct architecture tests passed |
|---|---:|
| gcc-debug | 25 |
| gcc-release | 25 |
| clang-debug | 25 |
| clang-release | 25 |
| once | 0 |

The new local log was incomplete and uncommitted when inspected. The new branch workflow result was absent from the reviewed commit. Neither is counted as passing evidence here.

The node's own incremental commit changes only its lifecycle and run records. The intervening merged changes introduce no identified architecture-test weakening, layer violation or engine-invariant regression.

## Non-blocking observations

- `tests/architecture/CMakeLists.txt:17–19` should specify every CPU matrix job.
- `research/evidence/EVD-ARCH-TESTS-GCC-13.yaml:7` records cleanup of `build/cpu-debug` while the preset uses `build/cpu-debug-g++-15`. Preserve the historical record and use the actual directory for future clean runs.

No project build or CTest execution was performed.

VERDICT: return
