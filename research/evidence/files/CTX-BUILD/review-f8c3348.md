SUBJECT: 1bc74aac1ed17a357749cce5df9b57299b24f7e9525d6a60a553d99e827217a4

Reviewer: codex (codex exec --sandbox read-only, reasoning effort medium; it wrote none of the node). Local paths are shortened to <repo> and <home>.

## Findings ledger

| Finding | State |
|---|---|
| F1. GCC dependencies omit headers analysed by clang-tidy | Fixed. Unchanged. |
| F2. A newly shadowing header can reuse a stale pass | Fixed. Unchanged. |
| F3. Cache identifiers conflate distinct paths | Fixed. Unchanged. |
| F4. The cache fixture does not establish failure exclusion or source invalidation | Fixed. Unchanged. |
| F5. Preset filters remove configuration-dependent layering checks | Fixed. Unchanged. |
| F6. Parallel listing fixtures can interfere with the layering check | Fixed. Separate fixture directories remain in use. |
| F7. Compiler-independent mutation tests remain outside the once suite | Withdrawn. A5 limits this obligation to CTX-BUILD's tests. |
| F8. The second scan can store a pass under obsolete configuration or compile commands | Fixed. Unchanged. |
| F9. A5's exclusive once-suite requirement contradicts the retained CPU presets | Fixed. Unchanged. |
| F10. The FAST claim incorrectly locates every runtime fixture tree beneath the build fixture directory | Fixed. Unchanged. |
| F11. Historical failures remain unresolved under the binding evidence rules | Withdrawn as a phase-1 blocker. Replacement evidence remains mandatory in phase 2. |
| F12. The jobs test rejects a valid one-job configuration | Fixed. Unchanged. |
| F13. Wrong-major refusal can miss the compiler selected by CMake | Fixed under the revised compiler-determination contract. |
| F14. The host compatibility guard does not establish its full claim | Fixed. Unchanged. |
| F15. A6 requires both CUDA presets to build, but the claim covers compilation only for Release | Fixed. Both builds remain explicitly claimed. |
| F16. The pinned-major control mistakes toolkit discovery for an attempted compilation | Fixed. Discovery remains separately handled. |
| F17. CMake can identify a wrong-major compiler and fail before loading the IMCE check | Fixed under the lead-approved contract. |
| F18. The user-override refusal has an undocumented exception | Fixed. Both override cases remain registered. |
| F19. The refusal fixtures verify only part of the promised diagnostic | Fixed. `string(CONCAT)` preserves the literal semicolon. |
| F20. The incomplete-determination fixture accepts identification failure | Fixed. Both identification and implicit-link extraction diagnostics are required. |
| F21. The new CMake version guard rejects the recorded CI environment | New, blocking. |

## Blocking finding

### F21 — The required once suite fails with CI's recorded CMake version

- `cmake/cuda/tests/ImceCudaToolchainTest.cmake:184–188`
- `cmake/tests/CMakeLists.txt:507,514–519`
- `.github/workflows/build.yml:67–90,105–110`
- `CMakePresets.json:71–77`
- `docs/decisions/0002-toolchain-platforms-conventions.md:27,68,148`

The F20 repair introduces an unconditional version-equality requirement in `other_major_undetermined`.

```cmake
string(JSON _cmake_pin GET "${_pins}" host cmake version)
if(NOT CMAKE_VERSION VERSION_EQUAL _cmake_pin)
  message(FATAL_ERROR "CMake ${CMAKE_VERSION} differs from the pin ${_cmake_pin} "
                      "(cmake/toolchain.json); update this fixture")
endif()
```

The reference file pins the remote test host's CMake to **4.4.4**. ADR 0002 separately identifies **4.5.1** as the CMake version on the Ubuntu 26.04 GitHub runner.

I verified the actual recorded CI environment against the historical raw log underlying `EVD-BUILD-CI-109`. The file at commit `284db43`, `research/evidence/files/CTX-BUILD/ci-build-51377901002-once.log`, records the following.

| Log line | Recorded value |
|---|---|
| 17 | `Image: ubuntu-26.04` |
| 18 | `Version: 20261214.36.1` |
| 243 | `cmake version 4.5.1` |

Its SHA-256 is `f87f99c57255ecda0ff5d708bc37c180eda8e702f94ec96bb2869fef3a5c0bc4`, matching `research/evidence/EVD-BUILD-CI-109.yaml:20–21`.

**Failing scenario.** Apply the current workflow to that recorded runner environment.

1. The `once` job installs Doxygen and HDF5 and uses the runner's existing CMake 4.5.1.
2. It configures and builds `gcc-debug`, then invokes `ctest --preset once`.
3. The preset selects `imce.build.cuda.configure_other_major_undetermined`, registered with `EXPECT pass ONCE`.
4. The fixture compares 4.5.1 with 4.4.4 and terminates with the following fatal error, irrespective of whether the fake compiler produced both correct diagnostics.

```text
CMake 4.5.1 differs from the pin 4.4.4 (cmake/toolchain.json);
update this fixture
```

The required CI suite therefore fails in the environment of the recorded CI run. The reported successful host trial uses the pinned host toolchain and cannot establish compatibility with that runner.

This is a deterministic conflict between the new fixture and A3's CI obligation. It also affects A5's required CI execution of the once suite. It is separate from the outstanding phase-2 evidence.

**Fix.** Provision the pinned CMake and CTest 4.4.4 in the workflow before configuring the `once` tree, and verify that the selected executables report the expected versions. Alternatively, support the recorded CI CMake version explicitly in the fixture, establish its identification and determination diagnostics independently, and update the CUDA claim accordingly.

Preserve both diagnostic assertions, the failure-status check, the marker checks and the absence of the IMCE diagnostic. Keep the fixture in the once suite.

## Verification of previous blockers

**F19.** `cmake/cuda/tests/ImceCudaToolchainTest.cmake:169–173,205–209` now constructs the expected diagnostic from quoted fragments with `string(CONCAT)`. The semicolon survives construction and whitespace normalization. The literal comparison covers the pinned version, identified version and fake compiler path. It agrees with `cmake/cuda/ImceCudaCheck.cmake:16–19`.

**F20.** `cmake/cuda/tests/ImceCudaToolchainTest.cmake:189–196` now requires both CMake messages alongside the original conditions. The previous counterexample, where the fake creates `identified` and immediately exits unsuccessfully, lacks the successful identification message and fails the fixture. The additional implicit-link extraction assertion establishes the intended subsequent failure.

Both repairs preserve independent expected values.

## Non-blocking observations

- `.github/workflows/build.yml:95–98` overstates cache recovery after timeout. `cmake/ImceCheckTidy.cmake:310–330` publishes new pass entries only after Ninja returns and the second dependency scan completes. An interruption during analysis can leave completed individual analyses without published cache entries. Narrow the workflow comment to describe saving entries already published.
- The split restore and save steps leave the content validation performed by `ImceCheckTidy.cmake` intact. The increased CI timeouts do not alter A5's separate development-machine timing requirement.
- The recorded review-157 report has the SHA-256 declared in `EVD-BUILD-REVIEW-157`. Its reviewed commit, subject, failure verdict, six supported claims and run-log entry agree.
- The default brief exceeded 60,000 characters. Repeating the requested command with `--limit 100000` produced the specified subject.

## Acceptance and scope

| Item | Assessment |
|---|---|
| A1 — CPU presets | Existing coverage retained. Recorded replacement runs remain outstanding. |
| A2 — Layer targets and discovery | No incremental regression identified. |
| A3 — CI and policy enforcement | F21 prevents the required CI suite from passing in the recorded runner environment. |
| A4 — Attribution | Unchanged. |
| A5 — Timing, caching and suite selection | Cache validation and test selection retained. F21 affects the required once job. |
| A6 — Pinned CUDA toolchain | F19 and F20 are fixed for the pinned host. Both CUDA builds still require phase-2 evidence. |

I reviewed the committed range `b36202a4bddd..f8c334810840` and its commit messages. CTX-BUILD's changes are confined to its CUDA fixture, claim, evidence and run-log records, and its shared workflow. The range also contains separately attributed changes for CTX-F-PACKAGE, CTX-F-CORE, CTX-F-PERF, CTX-F-METERING, CTX-K-DD and CTX-K-OBSERVE. Their sanitizer-specific test exclusions and other changes require assessment in their owning nodes' reviews. They are outside this CTX-BUILD verdict.

I found no additional CTX-BUILD test weakening, layer violation or engine-invariant regression.

This was a static review. I did not build the project or run CTest. The unrecorded host trial was not treated as evidence. Recorded CPU and device rounds, timing measurements, replacement CI evidence and integration results remain phase-2 obligations.

VERDICT: return
