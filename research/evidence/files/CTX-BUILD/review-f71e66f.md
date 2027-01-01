SUBJECT: 2170bffb4543102d362139d1930073bdd1c35fa6fa728f076f2df8a03f5266e7

Reviewer: codex (codex exec --sandbox read-only, reasoning effort medium; it wrote none of the node). Local paths are shortened to <repo> and <home>.

## Findings ledger

| Finding | State |
|---|---|
| F1. GCC dependencies omit headers analysed by clang-tidy | Fixed. Unchanged. |
| F2. A newly shadowing header can reuse a stale pass | Fixed. Unchanged. |
| F3. Cache identifiers conflate distinct paths | Fixed. Unchanged. |
| F4. Cache fixture inadequately establishes failure exclusion and source invalidation | Fixed. Unchanged. |
| F5. Preset filters remove configuration-dependent layering checks | Fixed. Unchanged. |
| F6. Parallel listing fixtures interfere with layering checks | Fixed. Unchanged. |
| F7. Compiler-independent mutation tests remain outside the once suite | Withdrawn. A5 limits the labelling obligation to CTX-BUILD's tests. |
| F8. Second scan can cache a pass under obsolete configuration or compile commands | Fixed. Unchanged. |
| F9. Exclusive once-suite requirement contradicts retained CPU presets | Fixed. Explicit exceptions remain. |
| F10. FAST incorrectly locates every runtime fixture tree beneath the build fixture directory | Fixed. Documented exceptions remain. |
| F11. Historical failures remain unresolved | Withdrawn as a content-review blocker. All six unresolved-failure lists are empty, and F24 is now resolved. |
| F12. Jobs test rejects a valid one-job configuration | Fixed. Unchanged. |
| F13. Wrong-major refusal can miss the compiler selected by CMake | Fixed under the revised compiler-determination contract. |
| F14. Host compatibility guard does not establish its full claim | Fixed. Unchanged. |
| F15. A6 requires both CUDA builds while the claim covers only Release compilation | Fixed. Both builds remain covered. |
| F16. Pinned-major control mistakes toolkit discovery for attempted compilation | Fixed. Unchanged. |
| F17. CMake can fail before loading the IMCE wrong-major check | Fixed under the lead-approved contract. |
| F18. User-override refusal has an undocumented exception | Fixed. Both override cases remain registered. |
| F19. Refusal fixtures verify only part of the promised diagnostic | Fixed. Literal comparison remains intact. |
| F20. Incomplete-determination fixture accepts identification failure | Fixed for the pinned CMake. Unchanged. |
| F21. CMake version guard rejects the recorded CI environment | Fixed. Version-specific skip remains effective. |
| F22. CUDA claim attributes configuration fixtures to the wrong CI CMake version | Fixed. Corrected account remains consistent with CI-110. |
| F23. CPU matrix commands omit promised elapsed times | Fixed. All four timing records remain cited. |
| F24. WERROR successor cannot establish detection of a successful warning build | **Fixed.** WERROR-CONTROL-112 establishes all four required outcomes. |

**New findings:** None.

## Verification of F24

The replacement record `research/evidence/EVD-BUILD-WERROR-CONTROL-112.yaml:7–14` uses the GCC Debug preset, explicitly disables warnings-as-errors, selects the exact warning fixture and requests failure output.

I independently inspected `.imce-evidence/CTX-BUILD/evd-build-werror-control-112-01020408`.

| Required outcome | Raw log lines | Assessment |
|---|---:|---|
| Exactly the intended fixture ran and failed | 57–59, 103, 111–113 | Confirmed |
| The deliberate unused-variable warning appeared | 82–86 | Confirmed |
| ImceExpect detected successful command execution | 97–98 | Confirmed |
| CTest reported the expected test failure | 103–113 | Confirmed |

The log identifies GNU 15.2.0 for both the outer and nested configurations. The warning originates from `cmake/fixtures/project/foundation/warning/warning.cc:4` and names `unused_value` with `[-Wunused-variable]`.

The nested build proceeds through linking. `cmake/ImceBuildFixture.cmake` propagates unsuccessful build steps as fatal errors. The recorded diagnostic comes from `cmake/ImceExpect.cmake:33–34`, whose condition requires the nested command to have succeeded while failure was expected.

This distinguishes the intended mutation from the unrelated configure failure, build failure or missing-fixture scenarios identified in review 161.

The remote command exits zero after the expected inverted CTest failure. The input digest agrees before and after execution.

The successor mapping in `research/claims/CLM-BUILD-CHECKS.yaml:49–57` correctly names WERROR-CONTROL-112 and describes the observed diagnostic evidence. The historical failure and previous successor remain intact.

**F24 is resolved.**

## Record integrity and scope

I reviewed all three commit messages and the committed changes in `d0f28d4..f71e66fe3e5f`.

- The new warning-control log matches its recorded SHA-256 and size of 6,166 bytes.
- The saved REVIEW-161 report matches its recorded SHA-256, previous subject and return verdict.
- All six claims replace WERROR-CONTROL-111 with WERROR-CONTROL-112. Only CHECKS changes its retirement mapping.
- Claim statements, acceptance text and claim specifications remain unchanged.
- Every cited result passes the repository's current specification, prerequisite-export and tested-input comparisons.
- `ops.unresolved_failures` returns an empty list for each of the six claims.

All ten changed paths are permitted research bookkeeping. No production code, test implementation, expected value, workflow, layer target or engine invariant changed. No test was weakened.

## Acceptance assessment

| Item | Assessment |
|---|---|
| A1 — PRESETS | Supported by the unchanged CPU matrix and once results. |
| A2 — LAYERS | Supported by the previously reviewed layering, discovery, incremental-build and mutation coverage. |
| A3 — CHECKS | Supported. The replacement warning-policy successor resolves the remaining evidence defect. |
| A4 — NOTICE | Supported by the unchanged attribution and vendored-content check. |
| A5 — FAST | Supported by the unchanged timing, suite-selection and cache evidence. |
| A6 — CUDA | Supported by both recorded toolkit builds and the retained configuration and compatibility fixtures. |

## Non-blocking observations

- The default brief invocation still exceeds 60,000 characters. Repeating it with `--limit 100000` produced the requested review subject.
- The successor command itself inverts CTest's status. Its retained output independently establishes the required failure reason for this recorded run. Future repetitions must likewise inspect the diagnostic before assigning a passing verdict.
- Claim resealing and the new accepting review record remain pending under the normal lifecycle.

This was an independent, read-only incremental review. I did not build the project or run CTest.

All previous blocking findings are resolved. The increment introduces no new blocking defect.

VERDICT: accept
