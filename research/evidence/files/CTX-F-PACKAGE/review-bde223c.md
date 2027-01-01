SUBJECT: 263e87870847286fc8c7e516b8c8a52aa411951025e5185deb031520b77549c4

Reviewer: codex (codex exec --sandbox read-only, reasoning effort medium; it wrote none of the node). Local paths are shortened to <repo> and <home>.

## Findings ledger

| Previous finding | State | Assessment |
|---|---|---|
| 1. Preset fixture breaks layering | Fixed | The fixture remains under the excluded scratch directory. |
| 2. UBSan and coverage flags rejected | Fixed | The accepted flags remain unchanged. |
| 3. Component build type omitted | Fixed | All default and CUDA component configurations now receive the outer build type. |
| 4. Incomplete provider coverage | Fixed | Individual and combined cases cover all eight providers. |
| 5. Insufficient preset verification, including review 2 blocker 1 | Fixed | Independent member comparisons remain intact. |
| 6. False-valued component names | Fixed | Both regression cases remain intact. |
| Review 2 blocker 2. All-layers provider results | Fixed | All eight absent providers are checked. |
| Non-blocking CMake version attribution | Fixed | The corrected attribution remains intact. |
| Opt-in route, CUDA deferral and baselines | Fixed | Default installation, toolkit-only verification and baseline checks agree with their respective scopes. |
| Ownership and outstanding evidence | Fixed for ownership | The incremental commit changes only PACKAGE outputs and records. Fresh evidence remains outstanding. |
| Review 4 blocker 1. Incorrectly reported passing package tests | Fixed for the planned round | Twelve CPU and thirteen toolkit tests are registered. |
| Review 5 blocker 1. Incorrect UBSan trial commit | Fixed | The unsupported attribution remains absent. |
| Review 9 F1. Incorrect installation matrix | Fixed | The 23 default requests and dependency-discovery description remain consistent. |
| Review 9 F2. Reversed compiler flag ordering | Fixed | The ordering assertion remains absent. |
| Review 9 F3. Excessive suppression guarantee | Fixed | The matching fields and runtime controls remain accurately bounded. |
| Review 9 F4. Superseded passing evidence | Fixed for the planned round | Historical results remain identifiable. Fresh results are required before sealing. |
| Review 9 observation. Obsolete preset interface | Fixed | Both root includes remain correctly described. |
| Review 9 observation. Obsolete CUDA explanation | Fixed | The toolkit-only execution scope is explicit. |
| Review 10 B1. Unchecked build type and Release flags | Fixed | The preset claim covers inherited names and explicit table entries. |
| Review 10 B2. Incomplete suppression matching explanation | Fixed | All three matching fields and the possibility of suppressing genuine IMCE leaks are documented. |
| Review 11 B1. Extra suppression entries can escape the check | Fixed | Exact hexadecimal comparison rejects every additional byte, including the bracket-bearing counterexample. |
| `ab0997a` B1. CUDA installation is never tested | Fixed | A separate CUDA-enabled installation is built and consumed. |
| `ab0997a` B2. Both consumers allegedly use the installation | Fixed | The claim distinguishes the installed and source-tree consumers. |
| `ab0997a` B3. Consumers allegedly execute on the GPU | Fixed | Host execution and the absence of GPU computation are explicit. |
| `834c47b` B1. CUDA component configurations omit the outer build type | Fixed | Both requests share `_probe`, which supplies `CMAKE_BUILD_TYPE`. Both check the relocated `IMCE_DIR`. |
| `834c47b` B2. Prefix matches accept different CUDA targets and libraries | Fixed for the reported counterexample | The new controls reject `CUDA::cufft_static` and `libcufft_static.a`. A separate export-parsing defect remains below. |
| New B1. The twelve-test configuration statement is false | Open | The preset test deliberately configures projects using different compilers, build types and options. |
| New B2. Conditional export entries can satisfy the whole-entry check | Open | The parser loses generator-expression boundaries before testing list membership. |

## Blocking findings

### B1. The revised configuration statement incorrectly covers the preset test

`research/claims/CLM-PACKAGE-INSTALL.yaml:44–48`  
`tests/package/package_test.cmake:694–708`  
`cmake/package/presets.json:13–24,69–92`  
`cmake/presets/base.json:23–50`

The revised claim identifies all twelve CPU tests and then says every nested project they configure uses the outer compiler, build type and Ninja, with default IMCE options except for the named FFTW and CUDA cases.

This is false in the intended environment.

**Failing scenario.** In the `cpu-debug` round with `g++-15`, `imce.package.presets` configures `imce-asan` using its inherited `clang` and `release` presets. That selects `clang++-21` and Release. The same test configures `imce-openmp` with `IMCE_WITH_OPENMP=ON`.

All those configurations can succeed exactly as intended while contradicting the installation claim. Every proposed CPU round includes at least one such mismatch.

**Fix.** Limit the statement to the installation, consumer, component and header projects. Explicitly exclude the preset configurations governed by `CLM-PACKAGE-PRESETS`. For example:

> The twelve package tests registered in CPU builds pass in the four recorded CPU configurations. The installation, consumer, component and header projects use the outer compiler, build type and Ninja. The preset test configures the six non-CUDA presets with their own settings, as described in CLM-PACKAGE-PRESETS.

This requires a wording correction only. The preset test should retain its existing behavior.

### B2. The export matcher can report a conditional dependency as a whole unconditional entry

`research/claims/CLM-PACKAGE-INSTALL.yaml:120–129`  
`tests/package/package_test.cmake:254–262,278–284,303–313`

The revised claim requires the exported `IMCE::foundation` link entries to contain each specified CUDA target as a whole entry.

`link_entries()` removes every `>` character and both spellings of the `LINK_ONLY` opening marker across the entire property. It then treats the resulting text as a CMake list. Semicolons inside other generator expressions consequently become apparent entry boundaries.

**Failing scenario.** An exported interface contains a Debug-only group such as:

```cmake
$<$<CONFIG:Debug>:CUDA::cudart;CUDA::cufft>
```

The matcher produces a list whose second element is exactly `CUDA::cufft`. The membership check therefore succeeds even though that dependency is conditional and inactive in the recorded Release configuration.

The executable check does not independently establish the direct exported target identity. For example, a separate Release dependency supplying the cuFFT library through `$<TARGET_FILE:CUDA::cufft>` can place `libcufft.so` on the executable link command without providing the claimed whole `CUDA::cufft` target entry. The component flag and host consumer can still succeed.

The existing static-variant control does not exercise this case.

**Fix.** Preserve generator-expression boundaries when examining the exported property. Accept a complete literal target or a complete `LINK_ONLY` wrapper around that target. Reject unsupported nested expressions for this assertion, or use a consumer-side CMake check that establishes the intended active dependencies in the tested configuration. Add a negative control containing a semicolon-separated conditional group whose final element is `CUDA::cufft`.

## Non-blocking observations

- **Architecture forwarding.** `tests/package/CMakeLists.txt:81–85` encodes architecture separators correctly for transport into the script. `tests/package/package_test.cmake:30–32,253,295–299` reconstructs the semicolon list before passing it through `run()`, where unquoted `${ARGN}` can split it again. A multi-architecture value such as `80;86` therefore remains vulnerable to argument splitting. The specified preset uses only `86`, so this does not block the recorded environment.
- **Link command isolation.** `tests/package/package_test.cmake:267–276,354–362` now selects the executable-producing Ninja line and compares complete library basenames. This resolves the original prefix defect. A future compound Ninja command could contain library paths belonging to a separate shell command on that same line. The committed consumer has no such additional command.
- **Shared-library version wording.** `CLM-PACKAGE-INSTALL.yaml:128` describes `.so[.<n>]`, while `package_test.cmake:272` accepts any number of numeric suffix groups. Writing `.so[.<n>...]` would align the descriptions.
- **Acceptance wording.** `research/contexts/CTX-F-PACKAGE.yaml:17–19` retains the ambiguity of “from a clean prefix” for `add_subdirectory`. The detailed claim adequately explains the actual sequence of source-tree consumption followed by installation into a clean prefix.
- **FFTW wording.** `CLM-PACKAGE-INSTALL.yaml:24–41` now identifies the exception. “The FFTW-enabled build cannot be installed” would express the behavior more directly than “The FFTW part ... is not installed at all.” The preceding refusal description is accurate.
- **Test documentation.** `tests/package/CMakeLists.txt:2–5` says each step runs in its own directory and configures and builds nested projects. The steps share a scratch root, some consume existing fixtures, and the symbols step runs `nm`. The resource lock and fixture relationships remain appropriate.
- **Resolved wording observations.** The CPU registration count, provider absence on both installations, foundation archive attribution, host consumer description, preset configuration exception and exact suppression entry are now explicit. The positive and refusal CUDA probes both verify the relocated package directory.

## Records and verification

The generated brief matches the requested digest and HEAD. The incremental range `834c47b..bde223cf8747` contains one commit. Its changes are confined to the installation claim, PACKAGE tests and the preceding review report.

The committed review 11 report matches its recorded SHA-256, subject, reviewed commit and failing verdict. The additional PACKAGE reports for `ab0997a` and `834c47b` remain unpinned.

All four historical CPU evidence records report eleven passing package tests. I have treated the stated thirteen-test toolkit trial as unrecorded implementation feedback. Neither establishes the current claim specifications.

The brief still identifies active BUILD and ARCH-TESTS prerequisites, stale PACKAGE claims, missing fresh integration evidence naming `cmake`, and three unpinned EXEC-MODEL reports. Fresh CPU and toolkit results, prerequisite re-verification, report recording and resealing remain necessary before gluing. The revised PACKAGE scope requires no GPU computation record.

The suppression comparison and runtime controls remain intact. No existing test was weakened. The new CUDA expectations are independent of the implementation. I found no new ownership, layer or engine-invariant violation.

Reviewed the committed diff, commit message, generated brief, acceptance items, implementation, tests and records by inspection. No project build or CTest execution was performed.

VERDICT: return
