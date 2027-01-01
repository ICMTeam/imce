SUBJECT: 15ced1e5c3d06c08dd81afb197ddaa15c05126f1482342949a651d59be4796ea

Reviewer: codex (codex exec --sandbox read-only, reasoning effort medium; it wrote none of the node). Local paths are shortened to <repo> and <home>.

## Findings ledger

| Previous finding | State | Assessment |
|---|---|---|
| 1. Preset fixture breaks layering | Fixed | The fixture remains under the excluded scratch directory. |
| 2. UBSan and coverage flags rejected | Fixed | The accepted flags remain unchanged. |
| 3. Component build type omitted | Fixed | Component configurations retain the outer build type. |
| 4. Incomplete provider coverage | Fixed | Individual and combined cases cover all eight providers. |
| 5. Insufficient preset verification, including review 2 blocker 1 | Fixed | Independent member comparisons remain intact. The new cache assertion is addressed below. |
| 6. False-valued component names | Fixed | Both regression cases remain intact. |
| Review 2 blocker 2. All-layers provider results | Fixed | All eight absent providers are checked. |
| Non-blocking CMake version attribution | Fixed | Corrected attribution remains intact. |
| Opt-in route, CUDA deferral and baselines | Fixed | Default installation, deferred device verification and baseline checks remain consistent. |
| Ownership and outstanding evidence | Fixed | Changes remain within PACKAGE outputs and records. Fresh integration evidence remains outstanding. |
| Review 4 blocker 1. Incorrectly reported passing package tests | Fixed | Current package results are explicitly pending. |
| Review 5 blocker 1. Incorrect UBSan trial commit | Fixed | The unsupported attribution remains absent. |
| Review 9 F1. Incorrect installation matrix | Fixed | The claim matches the 23 requests, eight providers, combined diagnostic and HDF5 dependency discovery. |
| Review 9 F2. Reversed compiler flag ordering | Fixed | The ordering assertion is removed. Its replacement introduces B1 below. |
| Review 9 F3. Excessive suppression guarantee | Open | Matching caller frames and genuine locale leaks are acknowledged, but the revised guarantee still omits other matching fields. See B2. |
| Review 9 F4. Superseded passing evidence | Fixed | Both claims identify the relevant current runs as pending. The historical records remain intact. |
| Review 9 observation. Obsolete preset interface | Fixed | The interface describes both root includes correctly. |
| Review 9 observation. Obsolete CUDA explanation | Fixed | The claim and test comment reflect the pending device round. |

## Blocking findings

### B1. The preset claim asserts cache checks that the test does not perform

`research/claims/CLM-PACKAGE-PRESETS.yaml:39–46`  
`tests/package/package_test.cmake:402–409,496–499,527,572–587`

The revised claim explicitly says the test checks the cache variables and build type. The expected sanitizer cache entries contain `CMAKE_CXX_FLAGS` and the executable and shared linker flags. They contain neither `CMAKE_BUILD_TYPE` nor `CMAKE_CXX_FLAGS_RELEASE`.

The test checks inheritance of the preset named `release`, then compares the configured cache against the entries in its independent table. It never checks what build type that inherited preset supplied.

**Failing scenario.** If the hidden `release` preset supplied `Debug`, the sanitizer presets would still inherit the expected name and retain every explicitly checked sanitizer flag. The package preset test would accept that configuration despite the claim that it checks for Release. Likewise, changing the Release flags to omit `-DNDEBUG` would escape the cache comparison.

**Fix.** Either check the configured build type and claimed Release flags independently after configuration, or narrow the claim to the inheritance names and explicit cache entries actually checked. Preserve the existing comparisons.

### B2. The revised suppression guarantee still excludes valid LeakSanitizer matches

`research/claims/CLM-PACKAGE-PRESETS.yaml:68–78`  
`cmake/package/lsan.supp:3–11`  
`tests/package/package_test.cmake:631–685`

The revised text guarantees reporting whenever an allocation stack lacks a function name containing `newlocale`.

LeakSanitizer also matches source file names and library names in the symbolized allocation stack. This behavior is documented for the pinned compiler generation in the [Clang 21.1.0 sanitizer documentation](https://releases.llvm.org/21.1.0/tools/clang/docs/AddressSanitizer.html#suppressing-memory-leaks).

The suppression file also retains its opening statement that only C-library locale frames are covered, contradicting its expanded explanation and the existing synthetic fixture.

**Failing scenario.** Compile the existing unsuppressed `main` fixture with its debug information under the source filename `newlocale_probe.cc`. Its allocation stack can match the source filename even though no function name contains `newlocale`. The suppression can hide this leak under the same sanitizer settings. The existing controls use `leak.cc` and `suppressed.cc`, so neither exercises this distinction.

**Fix.** Describe matching against function, source-file and library names in the symbolized allocation stack. Remove the remaining C-library-only wording and restrict the reporting assertion to the demonstrated control. If retaining a broader assertion about filename matching, add a corresponding fixture.

## Non-blocking observations

- The component test contains 15 fixed requests and eight generated individual requests. The combined refusal and `find_dependency(HDF5 1.14 COMPONENTS C)` agree with the revised installation claim.
- The four historical CPU records each establish 11 package tests. Current package, sanitizer and device results remain outstanding as disclosed. The generated brief correctly identifies stale claims and integration coverage.
- The SHA-256 of the committed review 9 report matches `EVD-PACKAGE-REVIEW-9`. Its commit, subject, failing verdict and run-log entry agree.
- The only executable test-file change is a comment. No test was weakened. Existing independent expectations and baseline controls remain unchanged.
- The incremental changes introduce no layer or engine-invariant violation.

Reviewed `git diff 8c3b8d19321e..8b45f99c1289`, both commit messages, the generated brief, implementation, tests and records by inspection. The generated subject matches the requested digest. No project build or CTest execution was performed.

VERDICT: return
