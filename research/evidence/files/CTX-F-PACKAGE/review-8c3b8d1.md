SUBJECT: 31b86895b120fb669499853df3e18524bac2190d519dc63777c37230cf7096e8

Reviewer: codex (codex exec --sandbox read-only, reasoning effort medium; it wrote none of the node). Local paths are shortened to <repo> and <home>.

## Findings ledger

| Previous finding | State | Assessment |
|---|---|---|
| 1. Preset fixture breaks layering | Fixed | The fixture remains under the excluded scratch directory. |
| 2. UBSan and coverage flags rejected | Fixed | The revised flags satisfy the layering allowlist. |
| 3. Component build type omitted | Fixed | Component configurations retain the outer build type. |
| 4. Incomplete provider coverage | Fixed | Individual and combined cases now include HDF5. The claim discrepancy is F1 below. |
| 5. Insufficient preset verification, including review 2 blocker 1 | Fixed | Independent member-by-member comparisons remain intact and cover the split includes. |
| 6. False-valued component names | Fixed | Required flags are read by value. Both regression cases remain intact. |
| Review 2 blocker 2. All-layers provider results | Fixed | All eight absent providers are checked. |
| Non-blocking CMake version attribution | Fixed | Corrected attribution remains intact. |
| Opt-in route, CUDA deferral and baselines | Fixed | The default installation route is implemented. Baseline membership is unchanged. The obsolete preset interface description is noted below. |
| Ownership and outstanding evidence | Fixed | The earlier records retain their coverage. Fresh integration evidence is outstanding for this round. |
| Review 4 blocker 1. Incorrectly reported passing package tests | Open | The rewritten claims again assert results that the cited records do not establish. See F4. |
| Review 5 blocker 1. Incorrect UBSan trial commit | Fixed | The unsupported trial attribution remains absent. |

## New blocking findings

### F1. The installation claim describes the wrong component matrix

`research/claims/CLM-PACKAGE-INSTALL.yaml:88–98,109–115`  
`tests/package/package_test.cmake:269–293`

The claim specifies 22 requests, seven providers and a combined refusal ending in `lapack.` The committed test contains 15 fixed requests and eight individual provider requests, making **23 requests**. Its combined refusal ends in `lapack, hdf5.`

The HDF5 change in `2b38af0` also adds `find_dependency(HDF5 1.14 COMPONENTS C)` to the installed configuration.

**Failing scenario.** The combined required-provider request produces the diagnostic expected by the committed test. That diagnostic contradicts the exact diagnostic in the claim.

**Fix.** Update the claim to describe all 23 requests, eight providers, the actual combined diagnostic, `IMCE_WITH_HDF5` and its dependency discovery. Retain the individual and combined checks.

### F2. The sanitizer claim reverses compiler flag ordering

`research/claims/CLM-PACKAGE-PRESETS.yaml:39–44`  
`cmake/package/presets.json:13–65`  
`tests/package/package_test.cmake:572–587`

The claim states that the Release flags precede the sanitizer flags. CMake passes `CMAKE_CXX_FLAGS` before `CMAKE_CXX_FLAGS_RELEASE`, as documented in the installed CMake 4.4 documentation at `Help/variable/CMAKE_LANG_FLAGS.rst`.

**Failing scenario.** A standard `imce-asan` Release compilation receives `-fsanitize=address -fno-omit-frame-pointer -g` before `-O3 -DNDEBUG`. The cache comparison passes because it checks the preset's cache entries without checking the effective compilation order.

**Fix.** Correct the ordering in the claim or remove the ordering assertion. If retaining an effective-flags assertion, inspect a generated compilation command for the expected flags and ordering. The optimized Release configuration itself is consistent with the lead decision.

### F3. The suppression guarantee exceeds what the suppression and fixtures establish

`cmake/package/lsan.supp:3–9`  
`research/claims/CLM-PACKAGE-PRESETS.yaml:65–76`  
`tests/package/package_test.cmake:636–685`

The suppression file says it covers only C-library locale frames and that a leak allocated anywhere else is still reported. The claim acknowledges function-name substring matching but still guarantees reporting under any other frame.

LeakSanitizer matches the allocation stack. The rule does not establish ownership of an allocation or establish that a matching allocation is intentionally retained.

**Failing scenario.** An IMCE-owned function named `imce::newlocale_cache` could call an ordinary allocation helper and lose its allocation. The matching caller frame suppresses the leak even though the helper has an unrelated name. The committed `fixture::newlocale` control already demonstrates that a non-glibc allocation can be suppressed.

I found no existing IMCE-defined C++ function containing `newlocale` in its name. That supports a bounded observation about the current source, not the general guarantee. The production call in `foundation/io/src/json.cc:188` and the locale tests also mean that an application-side failure to release a dynamically created locale cannot be ruled out by this suppression test.

**Fix.** Bound the claim and suppression-file documentation to the demonstrated behavior, explicitly covering matching allocation-stack frames and the possibility of suppressing genuine leaks. If the requirement is to exclude IMCE-owned leaks from suppression, narrow the suppression to the identified glibc retention path and add a negative control for an IMCE-owned allocation beneath a matching caller.

### F4. Current passing-result assertions rely on superseded evidence

`research/claims/CLM-PACKAGE-INSTALL.yaml:43–49,127–137`  
`research/claims/CLM-PACKAGE-PRESETS.yaml:77–78`  
`research/evidence/EVD-PACKAGE-DEBUG-GCC-1.yaml:6–13`

The installation claim states that the described tests pass remotely in all four CPU configurations. The preset claim states that sanitizer runs show the three locale tests passing under both presets.

The four cited test records cover the preceding implementation with 11 package tests. They cannot establish the revised default installation route, `old_route`, FFTW installation refusal, eight-provider matrix, split presets or new suppression test. They also contain no sanitizer-suite runs establishing the locale assertion.

**Failing scenario.** The current `imce.package.suppressions` test could fail in one of the four configurations while every cited historical record continued to show its original passing result. The brief correctly identifies both claims and their integration coverage as stale.

**Fix.** Until phase 2, describe these as expected outcomes or pending verification. Record the four current package rounds and the applicable sanitizer results before asserting those passes and resealing. Preserve the historical records.

## Non-blocking observations

- `research/interfaces/package.json:41` still describes a user-presets file and says inclusion from the root is outstanding. `CMakePresets.json:8` already includes both files. Update the interface description.
- `tests/package/package_test.cmake:395–396` and `research/claims/CLM-PACKAGE-INSTALL.yaml:119–121` retain the former CUDA-toolchain explanation. The branch now pins CUDA 12.9.86 and GCC 14. Describe the actual pending device verification separately.
- The replacement of `no_route` with `old_route` follows the changed installation contract. I found no weakening of the baseline controls, individual provider checks, false-valued component regressions or preset member comparisons.
- The FFTW refusal test independently checks configure success, the stated diagnostic, installation failure and an empty installation prefix.
- The previous review report's SHA-256 matches its evidence record. The historical seal and glue entries identify the previously reviewed commit.
- The broader commit range contains changes belonging to other M1 nodes. This assessment covers PACKAGE outputs, including the HDF5 package changes introduced by `2b38af0`. I found no new layer or engine-invariant violation in those outputs.

Reviewed the incremental changes from `3ead2a7e9398` through `8c3b8d19321e`, the commit messages, generated brief, implementation, tests and records by inspection. The generated subject matches the requested digest. No project build or CTest execution was performed.

VERDICT: return
