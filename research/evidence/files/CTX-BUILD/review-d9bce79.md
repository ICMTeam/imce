SUBJECT: 5f69d8b27eef062dbd3df134eb213b584ba772dd446cfae87baef0c88682e083

Reviewer: codex (codex exec --sandbox read-only, reasoning effort medium; it wrote none of the node). Local paths are shortened to <repo> and <home>.

## Findings ledger

| Finding | State |
|---|---|
| F1. GCC dependencies omit headers analysed by clang-tidy | Fixed. The LLVM scanner and regression fixture remain intact. |
| F2. A newly shadowing header can reuse a stale pass | Fixed. Dependency rediscovery and shadowing tests remain intact. |
| F3. Cache identifiers conflate distinct paths | Fixed. Path digest identifiers and their regression test remain intact. |
| F4. The cache fixture does not establish failure exclusion or source invalidation | Fixed. Both checks remain intact. |
| F5. Preset filters remove configuration-dependent layering checks | Fixed. Configuration-specific layering coverage remains intact. |
| F6. Parallel listing fixtures can interfere with the layering check | Fixed. Fixture isolation remains intact. |
| F7. Compiler-independent mutation tests remain outside the once suite | Withdrawn. A5 explicitly limits the labelling obligation to CTX-BUILD's tests. |
| F8. The second scan can store a pass under obsolete configuration or compile commands | Fixed. The snapshot implementation and mutation assertions remain intact. |
| F9. A5's exclusive once-suite requirement contradicts the retained CPU presets | Fixed. The acceptance text and preset filters remain consistent. |
| F10. The FAST claim incorrectly locates every runtime fixture tree beneath the build fixture directory | Fixed. The corrected statement remains unchanged. |
| F11. Historical failures remain unresolved under the binding evidence rules | **Fixed.** The five matching reruns and the reviewed CI successor discharge all eight historical failures under the current rules. |

**New blocking findings:** None.

## F11 verification

I evaluated the repository's read-only `unresolved_failures` function against HEAD independently of the implementer's report.

| Claim | Unresolved failures |
|---|---|
| CLM-BUILD-CHECKS | None |
| CLM-BUILD-FAST | None |
| CLM-BUILD-LAYERS | None |
| CLM-BUILD-NOTICE | None |
| CLM-BUILD-PRESETS | None |

Repository validation and `context_health` for CTX-OS also returned empty problem lists.

### Historical reruns

I compared the recorded types, commands, configurations, tested paths, claim specifications, prerequisite exports and source hashes.

| Historical failure | Resolving evidence | Recorded outcome |
|---|---|---|
| A1-GCC-69, A1-GCC-81 | LEGACY-A1-GCC-108 | 349/349 passed |
| A1-CLANG-69, A1-CLANG-81 | LEGACY-A1-CLANG-108 | 349/349 passed |
| RELEASE-CLANG-69 | LEGACY-RELEASE-CLANG-108 | 349/349 passed |
| CMAKE325-26 | LEGACY-CMAKE325-108 | 78/78 passed |
| WERROR-CONTROL-6 | LEGACY-WERROR-CONTROL-108 | Expected failure detected |
| CI-6 | CI-58 | Replacement workflow exercised the failed fixture successfully |

Each of the three full legacy CPU runs has exactly the union of the corresponding round-107 configuration's 267 passing test names and the 82 passing once-suite names. The sets are disjoint.

The CMake 3.25.2 log contains exactly the 78 layering tests present in the current configuration results. Its first line explicitly identifies the historical failure wording retained in the command field.

The warning-policy negative control is sound. `research/evidence/files/CTX-BUILD/legacy-werror-control-108.log:77–98` records the successful warning build, the expected-failure assertion detecting that success, CTest exit status 8 and the successful control verdict.

### CI-6 retirement

I accept the successor declared in `research/claims/CLM-BUILD-CHECKS.yaml:35–42`.

The historical workflow at `b7e305e` selected `cpu-debug` and `cpu-release` across two compiler values. The current `.github/workflows/build.yml:31–60` selects four compiler-specific configurations. Its separate once job runs the compiler-independent checks on the GCC Debug tree.

The original failure is identifiable in `research/evidence/files/CTX-BUILD/actions-6-tidy.txt:1–21`. Clang-tidy produced the intended implicit-bool-conversion diagnostic, but the fixture's diagnostic matcher rejected the wrapped output.

The successor exercises that same obligation:

- `cmake/tests/CMakeLists.txt:84–87` requires the header fixture to fail with the specific diagnostic.
- `cmake/ImceExpect.cmake:33–38` rejects an unexpected success or a mismatched diagnostic.
- `cmake/ImceCheckTidy.cmake:337–344` preserves the tool's diagnostic output before reporting failure.
- `research/evidence/files/CTX-BUILD/ci-build-51161125917-once.log:555–558` records the fixture passing.

CI-58 is a later result of the same evidence type supporting CHECKS. It covers the required paths by name and remains current on the claim specification, prerequisite exports and tested content.

The replacement therefore addresses the historical counterexample. The old workflow's command is obsolete, and the current review subject binds the retirement decision.

## CTX-OS prerequisite

The incremental range includes a separately reviewed CTX-OS repair. I checked the rule change in `docs/OS.md:119–140`, its implementation in `tools/imce_os/ops.py` and `tools/imce_os/model.py`, and the added regression cases in `tests/os/test_repair.py`.

The implementation requires direct coverage of previously tested paths within scope and scope paths beneath tested directories. A named successor must itself qualify, even when an ordinary rerun exists. The retirement is bound into the review subject and glue snapshot, and earlier subject formulas cannot authorize it.

The repair has current validation and test evidence, an independent accepting review in EVD-OS-REVIEW-74, and a sound glue manifest with unchanged exports. The recorded OS suite passed all 286 tests. The incremental test diff adds 165 lines without removing existing assertions.

## Acceptance and scope

| Item | Assessment |
|---|---|
| A1 — CPU presets | Supported by the current configuration and once results, corroborated by the legacy runs. |
| A2 — Layer targets and discovery | Supported by the unchanged layering checks, link probes, controls and mutation fixtures. |
| A3 — CI and policy enforcement | Supported by the configuration runs, once suite, warning control and accepted CI successor. |
| A4 — Attribution | Supported by the retained vendored-copy and NOTICE checks. |
| A5 — Timing, caching and suite selection | Supported by the retained round-107 results and fixtures. The legacy full-suite runs combine configuration and once tests, so their longer timings do not contradict the bounded FAST statement. |

No CTX-BUILD implementation, acceptance item or test changed in this range. The BUILD claim change adds the retirement declaration. Other implementation changes belong to the independently re-verified CTX-OS prerequisite.

I found no weakened test, unsupported expected value, layer violation or engine-invariant regression introduced by this change.

## Non-blocking observations

- CI-58's GCC Release job still failed `imce.kernels.estimate.space.reference`. I independently compared the CI and local passing test names and confirmed this is the sole discrepancy. CHECKS establishes execution of the CPU configurations, and FAST establishes bounded timing. Neither claim asserts a completely successful repository-wide CI run. The failure remains relevant to integration.
- The retirement reason at `research/claims/CLM-BUILD-CHECKS.yaml:38–40` lists the four successful replacement jobs and omits GCC Release from its enumeration. CI-58's note and fifth source preserve that job's actual outcome. Including GCC Release in the workflow description would improve precision.
- CI-57's defective sources remain historical records. The current claim cites the corrected CI-58 evidence.
- The BUILD claims remain proposed. Attaching this review, verification, sealing and gluing are outstanding lifecycle steps.

I reviewed `0b779f88d289..d9bce79e760b`, the commit messages, generated brief, applicable rules, affected implementation, tests and committed evidence. The generated subject matches the requested digest. I did not build the project, run CTest or rerun the OS test suite.

VERDICT: accept
