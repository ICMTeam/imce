SUBJECT: d02138be7f89fe5361237a1412e813a242845750a920a10acf3d9bb5e996dfcf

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
| F13. Wrong-major refusal can miss the compiler selected by CMake | Fixed under the revised compiler-determination contract. |
| F14. The host compatibility guard does not establish its full claim | Fixed. Unchanged. |
| F15. A6 requires both CUDA presets to build, but the claim covers compilation only for Release | Fixed. Both builds remain explicitly claimed. |
| F16. The pinned-major control mistakes toolkit discovery for an attempted compilation | Fixed. Discovery remains separately handled. |
| F17. CMake can identify a wrong-major compiler and fail before loading the IMCE check | Fixed under the lead-approved contract. The new fixture has a separate verification defect, F20. |
| F18. The user-override refusal has an undocumented exception | Fixed. The equality exception is removed and the equal-path case is registered. |
| F19. The refusal fixtures verify only part of the promised diagnostic | Open, blocking. The replacement comparison removes a required literal semicolon. |
| F20. The incomplete-determination fixture accepts identification failure | New, blocking. |

## Blocking findings

### F19 — The full-message comparison removes the diagnostic's semicolon

`cmake/cuda/tests/ImceCudaToolchainTest.cmake:165–169,192–195`  
`cmake/cuda/ImceCudaCheck.cmake:16–19`  
`research/claims/CLM-BUILD-CUDA.yaml:28–29,44–46`

The replacement fixture correctly obtains the pin from the designated reference file and includes the fake compiler's path. Its construction of the expected message nevertheless changes the message.

```cmake
set(_diagnostic "the CUDA build needs CUDA ${_adr_major} (cmake/toolchain.json, ${_pin}); "
                "CMake identified NVIDIA ${_version} (${_fake})")
string(JOIN "" _diagnostic ${_diagnostic})
```

The two-argument value of `set` introduces a list separator between the fragments. The first fragment also contains the diagnostic's literal semicolon. Expanding `${_diagnostic}` unquoted divides the value at both separators. Joining with an empty delimiter removes both.

**Failing scenario.** For the 13.3.73 fake, production emits the following substring.

```text
(cmake/toolchain.json, 12.9.86); CMake identified NVIDIA 13.3.73
```

The fixture searches for the following substring.

```text
(cmake/toolchain.json, 12.9.86) CMake identified NVIDIA 13.3.73
```

Whitespace normalization preserves the difference. Consequently, `_at` is `-1` for the correct production message, and both wrong-major fixtures reject their intended outcome. A production regression removing the semicolon would instead satisfy that part of the comparison.

**Fix.** Construct the string directly from quoted arguments without passing it through an unquoted list expansion.

```cmake
string(CONCAT _diagnostic
  "the CUDA build needs CUDA ${_adr_major} (cmake/toolchain.json, ${_pin}); "
  "CMake identified NVIDIA ${_version} (${_fake})")
```

Keep the whitespace folding and literal `string(FIND)` comparison.

### F20 — The incomplete-determination fixture cannot distinguish identification failure

`cmake/cuda/tests/ImceCudaToolchainTest.cmake:134–141,177–183`  
`research/claims/CLM-BUILD-CUDA.yaml:47–50`  
`cmake/tests/CMakeLists.txt:507`

The revised claim explicitly states that CMake identifies the fake compiler but cannot complete its determination. The fixture establishes only that the fake received an identification-source invocation.

The fake creates `identified` before executing the C++ compiler. The new case accepts any failing configuration that leaves this marker, lacks `continued`, and contains no IMCE major diagnostic.

**Failing scenario.** Make the fake's identification compilation fail immediately after creating `identified`, for example by replacing its `exec` with `exit 1` for `other_major_undetermined`.

CMake then fails during compiler identification. The fixture sees all four conditions it requires and prints its success message asserting that the compiler was identified and determination was incomplete. It never establishes successful identification or the intended implicit-link extraction failure.

This is precisely the distinction the new case was intended to establish when resolving F17.

**Fix.** In addition to the existing conditions, require the normalized configure output to contain both of the pinned CMake implementation's messages.

```text
The CUDA compiler identification is NVIDIA 13.3.73
Failed to extract nvcc implicit link line.
```

The corresponding installed CMake sources are `CMakeDetermineCompilerId.cmake:458–459` and `Internal/CMakeNVCCParseImplicitInfo.cmake:155`. Literal substring checks would establish both the completed identification and the intended subsequent failure.

## Non-blocking observations

- F17's revised production contract appropriately distinguishes completed compiler determination from identification alone. The override's position is consistent with that contract.
- F18's implementation refuses pre-existing normal variables and cache entries, including the IMCE path itself. Both override fixtures exercise cache entries. A separate normal-variable fixture would improve coverage.
- Reading the expected pin from `cmake/toolchain.json` is consistent with A6 and ADR 0002. The file is the designated reference, and the fixture independently states the expected major.
- The pinned control's broad `continued` marker remains a potential improvement. Restricting it to compiler ABI or compiler-test compilation would give it a more precise meaning.
- The default brief exceeded 60,000 characters. Repeating the requested command with `--limit 100000` produced the specified subject.
- The SHA-256 of `research/evidence/files/CTX-BUILD/review-c9e72ee.md` matches `EVD-BUILD-REVIEW-156`. The reviewed commit, subject, failure verdict, supported claims and run-log entry agree.

## Acceptance and scope

| Item | Assessment |
|---|---|
| A1 — CPU presets | Existing coverage retained. F19 affects the required once-suite outcome. |
| A2 — Layer targets and discovery | No incremental regression identified. |
| A3 — CI and policy enforcement | Existing fixtures retained. Replacement CI evidence remains outstanding. |
| A4 — Attribution | Unchanged. |
| A5 — Timing, caching and suite selection | Both additional configuration fixtures have distinct work directories and once-suite registration. |
| A6 — Pinned CUDA toolchain | F17 and F18 are addressed. F19 and F20 prevent acceptance of the revised diagnostic and determination fixtures. |

I reviewed the committed range `c9e72eeee004..b36202a4bddd`, including the messages and changes in `79020ad` and `b36202a`. All changes are within CTX-BUILD's outputs or its own research records. I found no additional layer violation or engine-invariant regression.

This was a static review. I did not build the project or run CTest. The new fixtures have no recorded execution results. CUDA builds, timing measurements, replacement CI evidence and integration results remain subject to phase-2 verification.

VERDICT: return
