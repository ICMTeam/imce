SUBJECT: a277b8423adf7e52d0ec1c327bcea534e5867dd8087364ed37afaba85cb4604c

Reviewer: codex (codex exec --sandbox read-only, reasoning effort medium; it wrote none of the node). Local paths are shortened to <repo> and <home>.

## Findings ledger

| Finding | State |
|---|---|
| F1. GCC dependencies omit headers analysed by clang-tidy | Fixed. Unchanged. |
| F2. A newly shadowing header can reuse a stale pass | Fixed. Unchanged. |
| F3. Cache identifiers conflate distinct paths | Fixed. Unchanged. |
| F4. The cache fixture does not establish failure exclusion or source invalidation | Fixed. Unchanged. |
| F5. Preset filters remove configuration-dependent layering checks | Fixed. Unchanged. |
| F6. Parallel listing fixtures can interfere with the layering check | Fixed. Unchanged. |
| F7. Compiler-independent mutation tests remain outside the once suite | Withdrawn. A5 expressly limits the labelling obligation to CTX-BUILD's tests. |
| F8. The second scan can store a pass under obsolete configuration or compile commands | Fixed. Unchanged. |
| F9. A5's exclusive once-suite requirement contradicts the retained CPU presets | Fixed. The explicit exceptions remain. |
| F10. The FAST claim incorrectly locates every runtime fixture tree beneath the build fixture directory | Fixed. The documented exceptions remain. |
| F11. Historical failures remain unresolved under the binding evidence rules | Withdrawn as a content-review blocker. The mechanical unresolved-failure lists are now empty. F24 concerns the substantive adequacy of one named successor. |
| F12. The jobs test rejects a valid one-job configuration | Fixed. Unchanged. |
| F13. Wrong-major refusal can miss the compiler selected by CMake | Fixed under the revised compiler-determination contract. |
| F14. The host compatibility guard does not establish its full claim | Fixed. Unchanged. |
| F15. A6 requires both CUDA presets to build, but the claim covers compilation only for Release | Fixed. Both builds remain covered. |
| F16. The pinned-major control mistakes toolkit discovery for an attempted compilation | Fixed. Unchanged. |
| F17. CMake can identify a wrong-major compiler and fail before loading the IMCE check | Fixed under the lead-approved contract. |
| F18. The user-override refusal has an undocumented exception | Fixed. Both override cases remain registered. |
| F19. The refusal fixtures verify only part of the promised diagnostic | Fixed. The literal comparison remains intact. |
| F20. The incomplete-determination fixture accepts identification failure | Fixed for the pinned CMake. Both diagnostic assertions remain intact. |
| F21. The new CMake version guard rejects the recorded CI environment | Fixed. The version-specific skip remains effective. |
| F22. The revised CUDA claim attributes the configuration fixtures to the wrong CI CMake version | Fixed. The corrected account remains consistent with CI-110. |
| F23. The planned CPU matrix commands do not record the elapsed time promised by A5 and FAST | **Fixed.** All four completed matrix records contain the elapsed time of the full sequence. |
| F24. The named WERROR successor cannot establish that the fixture detected a successful warning build | **New, blocking.** |

## Blocking finding

### F24 — WERROR-CONTROL-111 accepts and records an unrelated fixture failure

Affected locations

- `research/claims/CLM-BUILD-CHECKS.yaml:49–57`
- `research/evidence/EVD-BUILD-WERROR-CONTROL-6.yaml:7–8`
- `research/evidence/EVD-BUILD-WERROR-CONTROL-111.yaml:7–8,21–31`
- `cmake/ImceExpect.cmake:17–38`
- `cmake/tests/CMakeLists.txt:160–174`

The historical failed command explicitly requires verification that `imce.build.werror.fixture_fails` **detects the successful warning build** when warnings-as-errors are disabled.

The new retirement reason reduces that requirement to the named fixture failing. The difference matters because this fixture has several independent ways to fail.

`ImceExpect.cmake` distinguishes them.

| Condition | Diagnostic |
|---|---|
| Required fixture missing | `fixture … does not exist` |
| Expected failure, but the build succeeded | `expected a failure, the command succeeded` |
| Build failed without the required warning-as-error diagnostic | `the output does not match …` |

Only the second outcome establishes the intended mutation.

The new record runs `! ctest` without requesting failure output. Its raw log, `.imce-evidence/CTX-BUILD/evd-build-werror-control-111-01020143:57–76`, establishes that exactly the intended test was selected, that it failed and that the inverted command exited successfully. It contains neither the successful warning build nor the assertion explaining the failure.

**Failing scenario.** The fixture's nested configure or build encounters an unrelated error on the test host. The nested command returns nonzero and its output lacks the expected `Werror` diagnostic. `ImceExpect.cmake:36–37` consequently fails the test. CTest reports the same single failed test, and the inverted command returns zero.

The recorded command and retained output accept this outcome exactly as they accept the intended mutation.

The ordinary matrix runs independently establish that `fixture_fails` and `fixture_control` work in their normal configurations. They provide good evidence for the policy itself. They cannot establish which branch produced the failure in the separate `build/werror-off` run.

The distinction also follows from the historical evidence. `EVD-BUILD-LEGACY-WERROR-CONTROL-108` retained the original successful-warning-build requirement. Its previous independent review, `research/evidence/files/CTX-BUILD/review-d9bce79.md`, specifically verified the successful build, the assertion detecting that success and the CTest failure status.

**Fix.** Record a fresh successor using the same GCC Debug configuration with `IMCE_WARNINGS_AS_ERRORS=OFF`. Capture the selected test's output with `--output-on-failure` or verbose CTest output. Require all of the following before assigning a passing verdict.

1. Exactly the intended fixture ran and failed.
2. The warning fixture produced the unused-variable warning.
3. `ImceExpect` reported `expected a failure, the command succeeded`.
4. The actual CTest outcome was the expected test failure.

Preserve the output and check the diagnostic explicitly so an unrelated failure cannot satisfy the control. Update the CHECKS retirement mapping and evidence list to cite the new result. Keep the existing records intact.

This repair requires no change to the frozen claim specifications or production tests. Changing the retirement mapping will produce a new review subject.

## Verification of F23

The four matrix commands now place configuration, compilation and testing inside the timed Bash group. Removing the previous tree occurs before measurement. The `&&` chain preserves failure propagation.

I verified the recorded commands against their raw log headers and checked their final timing lines.

| Preset | Tests passed | CTest time (s) | Complete sequence (s) |
|---|---:|---:|---:|
| gcc-debug | 492 | 744.14 | 787.885 |
| gcc-release | 492 | 242.44 | 324.509 |
| clang-debug | 492 | 672.02 | 710.062 |
| clang-release | 492 | 257.01 | 322.582 |

The elapsed-time lines are retained in the committed records.

- `EVD-BUILD-A1-GCC-112.yaml:54`
- `EVD-BUILD-RELEASE-GCC-112.yaml:55`
- `EVD-BUILD-A1-CLANG-112.yaml:55`
- `EVD-BUILD-RELEASE-CLANG-112.yaml:55`

Each log identifies the intended compiler, shows actual compilation, records successful execution of the same 492 named tests and ends with remote status zero and matching input digests.

The once comparison also succeeds.

| Record | Tests passed | CTest time (s) | `imce.build.tidy` time (s) |
|---|---:|---:|---:|
| ONCE-112 | 123 | 1034.35 | 969.29 |
| ONCE-WARM-112 | 123 | 73.60 | 8.55 |

Both runs use `build/gcc-debug`. The first removes its tidy cache. The second retains it. The selected test names agree exactly, and both cache and jobs fixtures pass.

The warm run is 960.75 seconds shorter. The change in the tidy test's own duration supports the cache explanation.

F23 is resolved.

## Round-4 records and successor review

### Record integrity

I checked the 13 new test records, REVIEW-160 and the five existing CI-110 source logs against their recorded SHA-256 digests and recorded sizes where present. All matched.

For the new test records, the raw logs identify the recorded commits and commands. The remote digest before and after each command agrees. The review report matches its recorded source hash.

I also checked the current claim specification digests, prerequisite exports, tested-input digests and declared input coverage for every cited result using the repository's read-only state and evidence functions. These checks passed.

Only `evidence` and `retired_failures` changed in the six parsed claim records. The specifications remain frozen.

### Historical failures

| Historical failure | Successor | Assessment |
|---|---|---|
| A1-GCC-69/81 | CPU-DEBUG-GCC-1 | Adequate. GCC 15 Debug, complete 615-test suite. |
| A1-CLANG-69/81 | CPU-DEBUG-CLANG-1 | Adequate. Clang 21 Debug, complete 615-test suite. |
| RELEASE-CLANG-69 | CPU-RELEASE-CLANG-1 | Adequate. Clang 21 Release, complete 615-test suite. |
| WERROR-CONTROL-6 | WERROR-CONTROL-111 | **Inadequate. F24.** |
| CMAKE325-26 | CMAKE325-107 | Adequate. Actual CMake 3.25.2 and all 78 current layering tests. |
| CUDA-DEBUG-1 | CUDA-DEBUG-3 | Adequate. Clean toolkit-only Debug build. |
| CUDA-RELEASE-1 | CUDA-RELEASE-3 | Adequate. Clean toolkit-only Release build with all four providers enabled. |
| CI-6 | CI-110 | Adequate for CHECKS. The replacement workflow includes the previously failing tidy header fixture. |
| ONCE-110 | ONCE-112 | Adequate ordinary rerun with identical command and configuration. |
| ONCE-WARM-110 | ONCE-WARM-112 | Adequate ordinary rerun with identical command and configuration. |

I independently obtained empty `ops.unresolved_failures` lists for all six claims.

That function checks successor identity, chronology, result type, tested paths, specification and freshness. The binding evidence rules assign substantive command equivalence to independent review. F24 falls within that responsibility.

### Legacy CPU coverage

All three legacy logs identify their compiler-suffixed build directories and show 279 object compilation steps apiece.

| Record | Complete sequence (s) | Tests passed |
|---|---:|---:|
| CPU-DEBUG-GCC-1 | 1757.901 | 615 |
| CPU-DEBUG-CLANG-1 | 1683.168 | 615 |
| CPU-RELEASE-CLANG-1 | 1283.115 | 615 |

I compared the selected test names. Each legacy suite equals the union of the 492 matrix tests and 123 once tests. The two sets are disjoint.

The recorded compilation and complete suite coverage support the replacements under the stated successor rule.

### Minimum CMake

The CMAKE325-107 log prints `cmake version 3.25.2` from the explicitly selected executable. The command uses `cmake-3.25` for both configuration and compilation, followed by `ctest-3.25`.

The log identifies GCC 15.2.0 and `build/min325`. Its 78 successful test names cover the complete current `imce.build.layering` selection.

The ordinary runner header's CMake 4.4.4 probe creates no ambiguity about the executable requested by this command.

### CUDA

Both new CUDA logs identify toolkit-only execution, NVIDIA 12.9.86, GNU 14.3.0 as the CUDA host compiler and GNU 15.2.0 as the C++ compiler.

I compared the CUDA object compilation entries with the tracked `.cu` paths. Both builds cover all 46 translation units.

The Release command retains cuBLAS, cuSOLVER, cuSPARSE and cuFFT. The pinned-host once rounds pass the version-specific incomplete-determination fixture alongside the other CUDA configuration fixtures. The per-configuration suites include `compat_inert`.

The CUDA mappings now name the current `-3` successors. The obsolete `-2` results receive no credit for the revised specification.

### CI and evidence lists

CI-110 remains cited only by CHECKS. Its supporting specification matches the current CHECKS specification. The four CPU jobs each report 492 successful tests. The once job includes the passing `imce.build.tidy.fixture_fails.header` case and the previously reviewed version-specific CUDA skip.

The revised lists do not cite CI-110 as fresh FAST or CUDA evidence.

## Acceptance assessment

| Item | Assessment |
|---|---|
| A1 / PRESETS | Supported by the four successful clean matrix runs and the successful once rounds. |
| A2 / LAYERS | Supported by the configuration-dependent layering, discovery, incremental-build and mutation tests, including the minimum-CMake successor. |
| A3 / CHECKS | Normal policy fixtures and CI coverage remain sound. F24 prevents acceptance of the historical warning-policy successor. |
| A4 / NOTICE | Supported by the passing vendored-content and attribution check. |
| A5 / FAST | F23 fixed. Timing, suite selection and the observed cache comparison are supported. |
| A6 / CUDA | Supported by both toolkit builds and the retained configuration and compatibility fixtures. |

## Non-blocking observations

- The default brief invocation still exceeds 60,000 characters. Repeating it with `--limit 100000` produced the requested subject.
- The legacy commands use `--fresh` without explicitly removing their compiler-suffixed trees. The logs show the expected full compilation activity. The initial absence of every previous build artifact cannot be independently established from those command texts alone. This does not defeat the stated successor criterion.
- The ordinary once commands do not specify `-j 16`. The four compiler-named matrix commands and all three legacy full-suite commands explicitly exercise that parallelism, including the combined fixture and layering workload.
- The previously noted workflow comment about recovery after a timeout and the historical CUDA source comments remain unchanged. Neither affects the recorded outcomes.
- The existing seals remain stale pending the normal review and resealing lifecycle. I have not treated those pre-acceptance seals as evidence of completion.

## Scope and conclusion

I reviewed the committed range `5d63743..d0f28d4dc104`, including all 15 commit messages.

The 22 changed paths consist of six claim records, fourteen evidence records, the saved review report and the node's run log. All are within the permitted research bookkeeping scope.

No production code, test implementation, expected value, workflow, acceptance text, layer target or engine invariant changed. No executable test was weakened in this increment.

This was a static independent review. I did not build the project or run CTest.

F23 is fixed. F24 is the sole blocking finding. The remaining repair is confined to the warning-policy successor evidence and its mapping.

VERDICT: return
