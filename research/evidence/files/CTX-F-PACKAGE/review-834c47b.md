SUBJECT: cdef80bfd375e5c7869a60224923837086965bc2e375cd965c56feda13cd78dc

Reviewer: codex (codex exec --sandbox read-only, reasoning effort medium; it wrote none of the node). Local paths are shortened to <repo> and <home>.

## Findings ledger

| Previous finding | State | Assessment |
|---|---|---|
| 1. Preset fixture breaks layering | Fixed | The scratch directory remains excluded from the layering check. |
| 2. UBSan and coverage flags rejected | Fixed | The accepted flags remain unchanged. |
| 3. Component build type omitted | Open | The original 23 requests retain the build type. Both new CUDA component requests omit it. See B1. |
| 4. Incomplete provider coverage | Fixed | The individual and combined default-build cases remain intact. |
| 5. Insufficient preset verification, including review 2 blocker 1 | Fixed | Independent member comparisons remain intact. |
| 6. False-valued component names | Fixed | Both regression cases remain intact. |
| Review 2 blocker 2. All-layers provider results | Fixed | All eight absent providers are checked. |
| Non-blocking CMake version attribution | Fixed | Corrected attribution remains intact. |
| Opt-in route, CUDA deferral and baselines | Fixed | The default installation, toolkit-only route and baseline checks are consistent with the revised scope. |
| Ownership and outstanding evidence | Fixed for PACKAGE ownership | The incremental diff contains only PACKAGE outputs and records. Fresh evidence remains outstanding. |
| Review 4 blocker 1. Incorrectly reported passing package tests | Fixed for the planned round | The current registrations distinguish twelve CPU tests and thirteen toolkit tests. |
| Review 5 blocker 1. Incorrect UBSan trial commit | Fixed | The unsupported attribution remains absent. |
| Review 9 F1. Incorrect installation matrix | Fixed | The original 23 requests and dependency-discovery description remain consistent. |
| Review 9 F2. Reversed compiler flag ordering | Fixed | The ordering assertion remains absent. |
| Review 9 F3. Excessive suppression guarantee | Fixed | The matching fields and runtime controls remain accurately bounded. |
| Review 9 F4. Superseded passing evidence | Fixed for the planned round | Historical results remain identifiable. Fresh evidence is required before sealing. |
| Review 9 observation. Obsolete preset interface | Fixed | Both root includes remain correctly described. |
| Review 9 observation. Obsolete CUDA explanation | Fixed | The revised explanation expressly limits execution evidence to a toolkit round. |
| Review 10 B1. Unchecked build type and Release flags | Fixed | The preset claim remains limited to inherited names and explicit entries. |
| Review 10 B2. Incomplete suppression matching explanation | Fixed | All three matching fields and possible suppression of genuine IMCE leaks remain documented. |
| Review 11 B1. Extra suppression entries can escape the check | Fixed | Exact hexadecimal comparison rejects every additional byte, including the previous bracket-bearing counterexample. |
| `ab0997a` B1. CUDA installation is never tested | Fixed | The new fixture builds, installs and consumes a separate CUDA-enabled tree. Two narrower verification defects remain below. |
| `ab0997a` B2. Both consumers allegedly use the installation | Fixed | The claim distinguishes the relocated installation from the default source-tree consumer. |
| `ab0997a` B3. Consumers allegedly execute on the GPU | Fixed | Host execution and the absence of GPU computation are explicit. |
| New B1. CUDA component configurations omit the claimed build type | Open | Neither new component configuration receives `CMAKE_BUILD_TYPE`. |
| New B2. CUDA export and link checks accept different target and library names | Open | Prefix matching accepts static variants of the specified targets and libraries. |

## Blocking findings

### B1. The CUDA component probes omit the outer build type

`research/claims/CLM-PACKAGE-INSTALL.yaml:43–46,114–122`  
`tests/package/package_test.cmake:282–286,295–300`

The revised claim says each nested project uses the outer compiler, build type and Ninja. Its stated exceptions concern IMCE options.

Both new component configurations pass the compiler and Ninja settings but omit `-DCMAKE_BUILD_TYPE=${BUILD_TYPE}`. The nested CUDA installation and executable consumer receive that setting. The existing default-build component requests also receive it at lines 389–392.

**Failing scenario.** The planned `imce-cuda` round uses Release. With no environment initialization of `CMAKE_BUILD_TYPE`, the two fresh Ninja component projects configure with an empty build type. Both can pass while a Release-specific component discovery defect remains undetected. The executable consumer requests only the four layers, so its Release configuration does not independently establish the five-component request or the combined CUDA/HDF5 refusal in Release.

**Fix.** Pass `"-DCMAKE_BUILD_TYPE=${BUILD_TYPE}"` to both new component configurations. This restores the same configuration discipline as the existing component matrix.

### B2. The export and link checks do not establish the specified CUDA names

`research/claims/CLM-PACKAGE-INSTALL.yaml:118–127`  
`tests/package/package_test.cmake:265–279,310–317`

The claim identifies five specific exported toolkit targets and five libraries on the consumer's link line.

The export check uses unrestricted `string(FIND)` over concatenated target files. The link check searches the entire verbose build output for `lib${_library}[._]`. Neither requires the exact target or library identity.

**Failing scenario.** Replace the exported cuFFT dependency `CUDA::cufft` with `CUDA::cufft_static`, using the corresponding static toolkit archive.

- `CUDA::cufft_static` contains the complete substring `CUDA::cufft`.
- `libcufft_static.a` matches `libcufft[._]`.
- The package component remains named `cufft`, so its presence check still succeeds.
- The host consumer exercises no cuFFT operation and can continue to produce its expected output.

The checks therefore accept an export without the specifically claimed `CUDA::cufft` target. The same prefix problem applies to other static variants. Additionally, searching all verbose build output does not establish that a match occurs on the executable's link command.

**Fix.** Compare complete toolkit target names in exported link dependencies, accounting for CMake's link-only expressions. Isolate the consumer's executable link command and compare complete library basenames, allowing appropriate shared-library version suffixes. Include a negative control for a similarly prefixed target and archive. Preserve the existing component and execution checks.

## Non-blocking observations

- **CPU scope.** `CLM-PACKAGE-INSTALL.yaml:43–46` would be clearer if it explicitly said “the twelve tests registered in CPU builds.” The subsequent CUDA-only qualification resolves which round exercises `cuda_install`.
- **Provider absence.** `CLM-PACKAGE-INSTALL.yaml:114` retains “the tests show their absence in default builds only.” The new CUDA installation also establishes absence of OpenMP, LAPACK and HDF5. A clearer formulation would say that the default installation reports all eight providers absent, then describe the CUDA installation separately.
- **FFTW exception.** `CLM-PACKAGE-INSTALL.yaml:7–11` still benefits from an explicit cross-reference to the FFTW exception at lines 24–40. The exception itself is documented correctly.
- **Archive attribution.** `CLM-PACKAGE-INSTALL.yaml:123–125` would be more precise naming the foundation archive as the archive containing the host calls to CUDA. The provider implementations and runtime calls reside in foundation. The other layers consume its interface.
- **Component discovery location.** `package_test.cmake:282–300` supplies the relocated prefix through `CMAKE_PREFIX_PATH`. The executable consumer additionally verifies `IMCE_DIR`. Pinning or checking that directory for the two component probes would make their provenance equally explicit. I found no evidence of another IMCE installation being selected in the specified environment.
- **Architecture forwarding.** `package_test.cmake:30–32,260–261` expands command arguments through an unquoted CMake list. A semicolon-separated architecture selection could be split. The recorded preset specifies the single architecture `86`, so this does not block the stated environment.
- **Test documentation.** `tests/package/CMakeLists.txt:31–35` describes the presets as configuring collectively and the suppressions as hiding only the locale entry. The more precise claim already explains that six presets configure in that test and that matching frames can suppress unrelated leaks.
- **Acceptance wording.** A1's “from a clean prefix” remains ambiguous for `add_subdirectory`. The revised claim adequately separates installation consumption from building the source tree and subsequently installing its IMCE component. A1 does not expressly require GPU computation or a CUDA-enabled subdirectory consumer.
- **Preset wording.** `CLM-PACKAGE-PRESETS.yaml:60–63` correctly identifies the separately executed toolkit round and its package-labelled subset.

## Records and verification

The generated brief matches the requested subject and HEAD. The incremental range contains exactly `f160d9090cf9` and `834c47b36ff8`. Both commit messages agree with their changes.

The committed `EVD-PACKAGE-REVIEW-11` report matches its recorded SHA-256, subject, reviewed commit and failing verdict. The additional `review-ab0997a.md` report is present but remains unpinned.

The brief identifies both active prerequisite contexts, stale PACKAGE claims, missing fresh integration evidence naming `cmake`, and three additional unpinned EXEC-MODEL reports. These remain separate bookkeeping and evidence obligations.

The reported toolkit trial is unrecorded. I have treated it as implementation feedback, without counting it as passing evidence. Fresh four-configuration CPU results, the toolkit result, prerequisite re-verification, integration coverage and resealing remain necessary. The revised scope requires no PACKAGE device record.

No existing test was weakened. The new expected component vector and expected consumer output are independent of the implementation. I found no new layer or engine-invariant violation.

Reviewed the requested committed diff, both commit messages, generated brief, acceptance items, implementation, tests and records by inspection. No project build or CTest execution was performed.

VERDICT: return
