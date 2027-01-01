SUBJECT: d72589f41a34f72c6f370b8d8d0dd93aa886032615c5d23f996d14571a29c691

Reviewer: codex (codex exec --sandbox read-only, reasoning effort medium; it wrote none of the node). Local paths are shortened to <repo> and <home>.

## Findings ledger

| Previous finding | State | Assessment |
|---|---|---|
| 1. Preset fixture breaks layering | Fixed | The fixture remains under the excluded scratch directory. |
| 2. UBSan and coverage flags rejected | Fixed | The accepted flags remain unchanged. |
| 3. Component build type omitted | Fixed | Component configurations retain the outer build type. |
| 4. Incomplete provider coverage | Fixed | Individual and combined default-build cases cover all eight providers. |
| 5. Insufficient preset verification, including review 2 blocker 1 | Fixed | Independent member comparisons remain intact. |
| 6. False-valued component names | Fixed | Both regression cases remain intact. |
| Review 2 blocker 2. All-layers provider results | Fixed | All eight absent providers are checked. |
| Non-blocking CMake version attribution | Fixed | Corrected attribution remains intact. |
| Opt-in route, CUDA deferral and baselines | Open | Installation and baselines remain correct. The replacement CUDA wording introduces B1–B3 below. |
| Ownership and outstanding evidence | Open | The PACKAGE outputs are unchanged. The latest commit also contains an unrelated review report, discussed below. |
| Review 4 blocker 1. Incorrectly reported passing package tests | Fixed for the planned round | The proposed CPU commands cover the current tests. Fresh results remain outstanding. |
| Review 5 blocker 1. Incorrect UBSan trial commit | Fixed | The unsupported attribution remains absent. |
| Review 9 F1. Incorrect installation matrix | Fixed | The 23 requests and dependency-discovery description remain consistent. |
| Review 9 F2. Reversed compiler flag ordering | Fixed | The ordering assertion remains absent. |
| Review 9 F3. Excessive suppression guarantee | Fixed | The matching fields and runtime controls remain accurately bounded. |
| Review 9 F4. Superseded passing evidence | Fixed for the planned round | Historical results remain identifiable. Fresh evidence is required before sealing. |
| Review 9 observation. Obsolete preset interface | Fixed | Both root includes remain correctly described. |
| Review 9 observation. Obsolete CUDA explanation | Open | The replacement explanation overstates the device round's coverage. |
| Review 10 B1. Unchecked build type and Release flags | Fixed | The claim remains limited to inherited names and explicit entries. |
| Review 10 B2. Incomplete suppression matching explanation | Fixed | All three matching fields and the possibility of suppressing genuine IMCE leaks remain documented. |
| Review 11 B1. Extra suppression entries can escape the check | Fixed | Exact hexadecimal comparison rejects every additional byte, including bracket-bearing comments and hidden entries. |
| New B1. CUDA installation is never tested | Open | The installation fixture creates a separate default CPU build. |
| New B2. Both consumers allegedly use the installation | Open | The subdirectory consumer builds from source. |
| New B3. Consumers allegedly execute on the GPU | Open | Both execute host-only checks. |

## Blocking findings

### B1. The planned device record cannot establish CUDA-enabled installation or export

`research/claims/CLM-PACKAGE-INSTALL.yaml:115–122`  
`research/contexts/CTX-F-PACKAGE.yaml:17–20`  
`tests/package/CMakeLists.txt:42–47`  
`tests/package/package_test.cmake:22–26,93–99,268–293`

The revised claim says that `imce.package.install` installs with the CUDA components during the device round.

The outer `imce-cuda` preset enables the CUDA runtime and four providers. The package test passes its outer compiler, build type, generator program and dependency cache to its script. It does not pass the CUDA options.

The install step deletes its scratch tree and configures a new project with `_common` and `BUILD_TESTING=OFF`. All five CUDA options default to OFF. It installs this nested tree.

The component test explicitly requires that installation to report CUDA and all four CUDA providers absent.

**Failing scenario.** The toolkit build succeeds. The device command runs all twelve package tests successfully. The installation tested by those tests contains no CUDA components. Even a defect confined to exporting a CUDA-enabled installation can escape this entire sequence.

This also leaves the positive CUDA installation and export portion of A1 untested.

**Fix.** Add a separate CUDA-enabled installation fixture that installs the actual `imce-cuda` build into a clean prefix, or configures a dedicated nested build with the five options explicitly enabled and the required CUDA toolchain settings. Check the five positive component results and build a consumer of that installation. Preserve the existing default-build absence and refusal controls.

Merely forwarding the CUDA arguments into the existing fixture would invalidate its negative provider expectations.

### B2. The subdirectory consumer does not build against the installation

`research/claims/CLM-PACKAGE-INSTALL.yaml:120–122`  
`tests/package/package_test.cmake:190–205,213–236`  
`tests/package/consumer/CMakeLists.txt:14–18`

The claim says both consumers build against the installation.

The `find_package` consumer uses a relocated copy of the installation and verifies its `IMCE_DIR`. The `add_subdirectory` consumer receives `IMCE_SOURCE_DIR` and builds IMCE directly from that source tree. Its installation occurs **after** its executable has been built and run.

**Failing scenario.** A CUDA-enabled installation has an unusable exported dependency. A source-tree consumer can still build and run successfully without reading that installation. Its success cannot establish that the exported package works.

**Fix.** Describe the two routes separately. The `find_package` consumer builds against the relocated installation. The `add_subdirectory` consumer builds against an independently configured source tree and subsequently installs its IMCE component into a clean prefix. If claiming CUDA coverage for both, explicitly enable CUDA in both respective builds.

### B3. Neither consumer exercises GPU execution

`research/claims/CLM-PACKAGE-INSTALL.yaml:120–122`  
`tests/package/consumer/consumer.cc:14–34`  
`tests/package/consumer/CMakeLists.txt:14–26`

The revised statement says that the consumers run on the GPU named by the device record.

Both consumer modes execute the same program. It checks four layer indices, parses JSON, serializes JSON and compares the resulting string. It performs no CUDA operation, requests no device execution and verifies no device result.

**Failing scenario.** The remote wrapper selects the intended GPU, but an IMCE CUDA execution path fails whenever invoked. Both consumer programs can still print `imce consumer: ok` and exit successfully.

**Fix.** Describe these as host executables running with the recorded GPU visible. To claim actual GPU execution, add an operation through IMCE's public device-capable interface, explicitly select the CUDA backend and check an independently known result with no CPU fallback.

Even the proposed weaker wording that both consumers link against a CUDA-enabled installation is currently unsupported, for the reasons in B1 and B2.

## Non-blocking wording and record observations

- **CPU rounds.** `CLM-PACKAGE-INSTALL.yaml:43–44` accurately describes the proposed four CPU executions, conditional on their succeeding. Both CPU test presets inherit `base` without the label exclusions. The current four historical results each cover eleven tests, while the current registration contains twelve. The future records must replace their evidentiary role before sealing.
- **Nested project defaults.** `CLM-PACKAGE-INSTALL.yaml:44–49` should qualify “with default IMCE options” with “except where specified below.” The FFTW fixture deliberately enables a provider, and the preset fixture uses explicit compiler and configuration selections. The subsequent descriptions already identify these exceptions.
- **FFTW exception.** `CLM-PACKAGE-INSTALL.yaml:7–11` would be clearer with an explicit reference to the FFTW exception described immediately afterward.
- **Toolkit record.** `CLM-PACKAGE-INSTALL.yaml:115–119` correctly describes toolkit-only visibility, the pinned `nvcc` and CUDA host compiler, and the corresponding log-header identification. The proposed toolkit command configures and builds the intended outer preset.
- **Preset record.** `CLM-PACKAGE-PRESETS.yaml:60–63` correctly distinguishes what `imce.package.presets` does from the separate toolkit and device commands. For precision, replace “build and test it” with “build it and run its package-labelled tests.” The proposed device command selects that subset.
- **Acceptance wording.** A1's phrase “from a clean prefix” is ambiguous for `add_subdirectory`. The existing test builds from source and installs afterward. Describing the clean relocated prefix and the independent source-tree route separately would resolve that ambiguity. A1 does not expressly require GPU computation, so B3 can be addressed by narrowing the claim. Its CUDA installation and export requirement still needs positive coverage.
- **Scope.** Commit `ab0997adf736` also adds `research/evidence/files/CTX-EXEC-MODEL/review-bce2159.md`. This belongs to CTX-EXEC-MODEL and is unpinned at the reviewed HEAD. The brief identifies it and two other EXEC-MODEL reports as glue blockers. Treat these as separate bookkeeping obligations under the specified blocking bar.
- **Review record.** The committed review 11 report's SHA-256 matches `EVD-PACKAGE-REVIEW-11`. Its subject, reviewed commit and failing verdict agree.

## Verification and remaining evidence

The generated brief matches the requested subject and HEAD. The PACKAGE implementation, tests, interface and acceptance text have no changes in `f8c3348..ab0997adf736`. No PACKAGE test was weakened. The existing independent preset expectations, provider refusal cases, baseline controls and exact suppression comparison remain intact. No new PACKAGE layer or engine-invariant violation was found.

The proposed evidence sequence still requires fresh CPU results, toolkit and device results covering the corrected claims, integration evidence explicitly naming `cmake`, prerequisite re-verification and claim resealing. The brief currently reports both prerequisite contexts active and both PACKAGE claims stale.

Reviewed the committed changes, commit messages, generated brief, implementation, tests and records by inspection. No project build or CTest execution was performed.

VERDICT: return
