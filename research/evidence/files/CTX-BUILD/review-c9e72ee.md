SUBJECT: cacb390f425210e981489d43c2353471769b0be19bad0bba11e50cacda2ada74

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
| F11. Historical failures remain unresolved under the binding evidence rules | Withdrawn as a phase-1 blocker. Replacement evidence and its review remain mandatory in phase 2. |
| F12. The jobs test rejects a valid one-job configuration | Fixed. Unchanged. |
| F13. Wrong-major refusal can miss the compiler selected by CMake | Fixed under the lead's revised contract. The independent compiler-selection implementation has been removed. See F17 for a separate limitation of the replacement hook. |
| F14. The host compatibility guard does not establish its full claim | Fixed. Sorting the macro listings preserves the substantive comparison. |
| F15. A6 requires both CUDA presets to build, but the claim covers compilation only for Release | Fixed. Both builds remain explicitly claimed. |
| F16. The pinned-major control mistakes toolkit discovery for an attempted compilation | Fixed. The fake handles toolkit discovery separately and compiles the identification source. |
| F17. CMake can identify a wrong-major compiler and fail before loading the IMCE check | New, blocking. |
| F18. The user-override refusal has an undocumented exception | New, blocking. |
| F19. The refusal fixtures accept an incorrect pinned version and a missing compiler path | New, blocking. |

## Blocking findings

### F17 — The rules override runs after additional fallible steps following compiler identification

`cmake/cuda/ImceCudaToolchain.cmake:14–24,69–77`  
`cmake/cuda/ImceCudaCheck.cmake:3–18`  
`research/claims/CLM-BUILD-CUDA.yaml:11–13,18–35`  
`cmake/cuda/tests/ImceCudaToolchainTest.cmake:116–123`

The revised claim guarantees the IMCE diagnostic when CMake identifies another major. Its exception covers a compiler CMake cannot identify at all.

The installed CMake 4.4 implementation has an intervening failure path:

- `CMakeDetermineCUDACompiler.cmake:163` performs compiler identification.
- `CMakeDetermineCompilerId.cmake:458–465,480–481` reports the identification and returns the compiler ID and version.
- `CMakeDetermineCUDACompiler.cmake:286–297` subsequently extracts NVIDIA's implicit link information.
- `Internal/CMakeNVCCParseImplicitInfo.cmake:155` raises a fatal error when it cannot extract the implicit link line.
- `CMakeCUDAInformation.cmake:51–54` loads the proposed IMCE override only after compiler determination completes.

**Failing scenario.** Use the new CUDA 13.3.73 fake with its identification compilation intact, but omit the implicit host-link command printed at `ImceCudaToolchainTest.cmake:121`. Its executable still contains the NVIDIA identification and version information. CMake reports the compiler identification, then terminates with `Failed to extract nvcc implicit link line.` The IMCE override never executes.

This is distinguishable from the lead's exception for a compiler CMake cannot identify. The compiler ID and version have already been established.

**Fix.** Either implement the diagnostic at a point that covers successful identification followed by failed implicit-link extraction, or obtain approval to define the contract in terms of successful completion of CMake's compiler-determination stage. In the latter case, explicitly document the intervening failure category and add a fixture that distinguishes it from both identification failure and successful determination.

### F18 — A user-supplied override equal to the IMCE path is accepted

`cmake/cuda/ImceCudaToolchain.cmake:69–76`  
`cmake/cuda/tests/ImceCudaToolchainTest.cmake:129–149`  
`research/claims/CLM-BUILD-CUDA.yaml:13–15,45–46`

The claim says a user-supplied `CMAKE_USER_MAKE_RULES_OVERRIDE_CUDA` is refused by name. The implementation refuses it only when its value differs from `IMCE_CUDA_CHECK`.

**Failing scenario.** On a fresh configuration, supply:

```sh
-DCMAKE_USER_MAKE_RULES_OVERRIDE_CUDA="$PWD/cmake/cuda/ImceCudaCheck.cmake"
```

The variable is defined, but the equality exception suppresses the refusal. Configuration proceeds to compiler identification. The existing fixture supplies a different path and cannot detect this exception.

**Fix.** Refuse a pre-existing user cache entry even when it names the IMCE file, while preserving any necessary internal re-entry handling. Add the equal-path case to the production-path fixtures. Alternatively, explicitly narrow the claim to conflicting overrides if that is the intended policy.

### F19 — The refusal fixtures verify only part of the promised diagnostic

`cmake/cuda/tests/ImceCudaToolchainTest.cmake:142,157–163`  
`research/claims/CLM-BUILD-CUDA.yaml:26–28,38–44`

The new regular expression accepts any pinned version matching `12\.[0-9.]+`. It stops after the identified compiler version and never checks the compiler path.

The claim specifies the pinned version and compiler path as components of the diagnostic and says the fixtures establish that message.

**Failing scenario.** Change the production diagnostic to report the following for the CUDA 13 fixture:

```text
the CUDA build needs CUDA 12 (cmake/toolchain.json, 12.0); CMake identified NVIDIA 13.3.73
```

The reported pin is incorrect and the compiler path is missing. Both wrong-major fixtures would still pass with analogous messages.

**Fix.** Independently specify the expected pin `12.9.86` from ADR 0002 and compare the normalized diagnostic against the complete expected message, including the fixture's known compiler path. A literal substring comparison avoids regular-expression escaping problems with filesystem paths.

## Non-blocking observations

- The pinned control's `continued` marker remains broad. Every invocation except version reporting, toolkit discovery and identification compilation creates it. In the inspected CMake 4.4 NVIDIA path, the new discovery handling addresses F16. Restricting this marker to `CMakeCUDACompilerABI.cu` or the compiler-test `main.cu` would make its meaning more robust.
- The replacement fixtures no longer exercise a compiler of the pinned major with a different minor version, or an identified non-NVIDIA compiler. Those would improve coverage of the major-only predicate.
- The old semicolon-related diagnostic truncation is gone. The new diagnostic expression is evaluated inside the fixture rather than transported through the old table.
- The default brief exceeds 60,000 characters. Repeating the requested command with `--limit 100000` produced the specified subject.
- The SHA-256 of `research/evidence/files/CTX-BUILD/review-851f7c9.md` matches `EVD-BUILD-REVIEW-155`. Its reviewed commit, subject, failure verdict and run-log entry agree.

## Acceptance and scope

| Item | Assessment |
|---|---|
| A1 — CPU presets | Existing BUILD coverage retained. |
| A2 — Layer targets and discovery | No incremental regression identified. |
| A3 — CI and policy enforcement | Existing fixtures retained. Replacement CI evidence remains outstanding. |
| A4 — Attribution | No change to attribution or vendored-copy enforcement. |
| A5 — Timing, caching and suite selection | Existing checks retained. The four configuration fixtures have distinct work directories and once-suite registration. |
| A6 — Pinned CUDA toolchain | F13 and F16 are addressed under the revised contract. F17–F19 prevent acceptance of the current claim. |

I reviewed `851f7c9bf094..c9e72eeee004`, including the commit messages and the changes in `3b217a8`, `de5e69f`, `9fc452b` and `c9e72ee`. The range also includes CTX-DEPS and CTX-F-PACKAGE outputs. Their ownership is identifiable from their context manifests, and their separate re-verification remains necessary. This report judges CTX-BUILD.

I found no additional layer violation or engine-invariant regression. I did not build the project or run CTest. The unrecorded host trial does not substitute for phase-2 results. CUDA builds, timing measurements, replacement CI evidence and integration results remain unverified.

VERDICT: return
