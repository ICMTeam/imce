SUBJECT: 508aaee38a2280b75c43317b09a228b2a18899263bec2251024b5e73c34f7098

Reviewer: codex (codex exec --sandbox read-only, reasoning effort medium; it wrote none of the node). Local paths are shortened to <repo> and <home>.

## Findings ledger

| Previous finding | State | Assessment |
|---|---|---|
| 1. Preset fixture breaks layering | Fixed | The fixture remains under the excluded scratch directory. |
| 2. UBSan and coverage flags rejected | Fixed | Accepted flags remain unchanged. |
| 3. Component build type omitted | Fixed | Component configurations retain the outer build type. |
| 4. Incomplete provider coverage | Fixed | Individual and combined cases cover all eight providers. |
| 5. Insufficient preset verification, including review 2 blocker 1 | Fixed | Independent member comparisons remain intact. |
| 6. False-valued component names | Fixed | Both regression cases remain intact. |
| Review 2 blocker 2. All-layers provider results | Fixed | All eight absent providers are checked. |
| Non-blocking CMake version attribution | Fixed | Corrected attribution remains intact. |
| Opt-in route, CUDA deferral and baselines | Fixed | Default installation, deferred device verification and baseline checks remain consistent. |
| Ownership and outstanding evidence | Fixed for PACKAGE | An intervening METERING commit is discussed separately below. |
| Review 4 blocker 1. Incorrectly reported passing package tests | Fixed | Current execution evidence remains a phase-2 obligation. |
| Review 5 blocker 1. Incorrect UBSan trial commit | Fixed | The unsupported attribution remains absent. |
| Review 9 F1. Incorrect installation matrix | Fixed | The 23 requests and dependency discovery remain consistent with the claim. |
| Review 9 F2. Reversed compiler flag ordering | Fixed | The ordering assertion remains absent. |
| Review 9 F3. Excessive suppression guarantee | Fixed | The revised mechanism covers function, module and source-file matches. Reporting is limited to the demonstrated control. |
| Review 9 F4. Superseded passing evidence | Fixed | Historical results remain identifiable. Current runs belong to phase 2. |
| Review 9 observation. Obsolete preset interface | Fixed | Both root includes remain correctly described. |
| Review 9 observation. Obsolete CUDA explanation | Fixed | The device deferral remains explicit. |
| Review 10 B1. Unchecked build type and Release flags | Fixed | The claim now covers inherited names and explicit table entries only. |
| Review 10 B2. Incomplete suppression matching explanation | Fixed | The claim and suppression-file comment describe all three matching fields and acknowledge suppression of genuine IMCE leaks. |
| New B1. Extra suppression entries can escape the check | Open | CMake list parsing can combine an active suppression with a comment, defeating the newly explicit rejection guarantee. |

## Blocking finding

### B1. The suppression-entry check can accept additional active suppressions

`research/claims/CLM-PACKAGE-PRESETS.yaml:72–73`  
`cmake/package/lsan.supp:8–9`  
`tests/package/package_test.cmake:602–612`

The revised claim says `imce.package.suppressions` fails whenever the suppression file contains anything other than the single permitted entry, excluding comments and empty lines.

The test reads the file using `file(STRINGS)` and iterates over the resulting CMake list. CMake does not split list separators between unmatched opening and closing square brackets. This behavior is documented in the [CMake 4.4 language reference](https://cmake.org/cmake/help/v4.4/manual/cmake-language.7.html#lists).

**Failing scenario.** Append these three lines to the committed suppression file.

```text
# Additional suppressions [
leak:ParseJson
# ]
```

LeakSanitizer sees a second active suppression, `leak:ParseJson`. CMake's list iteration combines the three lines into one element beginning with `#`. The comment filter discards that element, leaving `_entries` equal to `leak:newlocale`.

Neither synthetic fixture calls `ParseJson`. Consequently, both runtime controls retain their expected behavior while the additional suppression escapes detection.

This is a counterexample to the newly stated entry-check guarantee using ordinary ASCII suppression-file content in the pinned CMake environment. The committed suppression file itself contains only the intended entry.

**Fix.** Read the file as text with `file(READ)` and validate physical lines independently of CMake list parsing. Add a negative control containing an additional active suppression between bracket-bearing comments. Preserve the existing runtime controls and exact permitted entry.

## Non-blocking observations

- The revised suppression mechanism agrees with the [Clang 21.1.0 LeakSanitizer documentation](https://releases.llvm.org/21.1.0/tools/clang/docs/AddressSanitizer.html#suppressing-memory-leaks). Review 10 B2 is resolved independently of the new entry-validation finding.
- The requested range contains four commits. Intervening commit `5b6ef83` belongs to CTX-F-METERING and changes `foundation/metering/tests/resources_test.cc:150–159` and `research/claims/CLM-METERING-RESOURCES.yaml:13–20`. It disables two resident-memory upper-bound assertions under ThreadSanitizer. That change is outside PACKAGE ownership and requires its own node review and evidence. It is not attributed to the PACKAGE implementation commits.
- The PACKAGE commits change only the suppression-file comments, preset claim and node records. No PACKAGE test was weakened. Existing independent expectations, installation checks, baseline snapshots and refusal controls remain intact.
- The committed review 10 report's SHA-256 matches `EVD-PACKAGE-REVIEW-10`. Its subject, reviewed commit, failing verdict and run-log entry agree.
- No PACKAGE layer or engine-invariant violation was introduced.

## Phase 2

The following remain outstanding under the specified M1 layer-end procedure.

- Fresh `imce.package.*` results in all four CPU configurations, including the suppression test. Each historical CPU record covers 11 tests.
- Sanitizer execution demonstrating the three locale tests passing under `imce-asan` and `imce-lsan`.
- The `imce-cuda` device round, including CUDA-enabled installation and consumer verification.
- Fresh integration evidence covering `cmake`, prerequisite re-verification and claim resealing.

The final revision removes the explicit sentence identifying the outstanding locale runs from the preset claim. The claim still excludes full sanitizer-suite execution from its scope. I have treated those runs as phase 2 in accordance with the lead's direction.

Reviewed `git diff 8b45f99c1289..9ec72de38c9c`, all four commit messages, the generated brief, implementation, tests and records by inspection. The generated subject matches the requested digest. No project build or CTest execution was performed.

VERDICT: return
