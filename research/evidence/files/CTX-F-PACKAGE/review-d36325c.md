SUBJECT: a97eb8cdbe4cdd7a81e8d15faf6406eff2937c0fc0e263c613bdc0bd8d5bf8db

Reviewer: codex (codex exec --sandbox read-only, reasoning effort medium; it wrote none of the node). Local paths are shortened to <repo> and <home>.

## Findings ledger

| Previous finding | State | Assessment |
|---|---|---|
| 1. Preset fixture breaks layering | Fixed | The fixture remains within the excluded scratch directory. |
| 2. UBSan and coverage flags rejected | Fixed | Accepted flags remain unchanged. |
| 3. Component build type omitted | Fixed | Component configurations receive the outer build type. |
| 4. Incomplete provider coverage | Fixed | Individual and combined cases cover all eight providers. |
| 5. Insufficient preset verification, including review 2 blocker 1 | Fixed | Independent member comparisons remain intact. |
| 6. False-valued component names | Fixed | Both regression cases remain intact. |
| Review 2 blocker 2. All-layers provider results | Fixed | All eight absent providers are checked. |
| CMake version attribution | Fixed | Corrected attribution remains intact. |
| Opt-in route, CUDA deferral and baselines | Fixed | The default route, toolkit scope and baseline checks agree. |
| Ownership and outstanding evidence | Fixed for ownership | Fresh execution evidence remains outstanding. |
| Review 4 blocker 1. Incorrectly reported passing package tests | Fixed for the planned round | Twelve CPU and thirteen toolkit tests are registered. |
| Review 5 blocker 1. Incorrect UBSan trial commit | Fixed | The unsupported attribution remains absent. |
| Review 9 F1. Incorrect installation matrix | Fixed | The 23 default requests and dependency-discovery description agree. |
| Review 9 F2. Reversed compiler flag ordering | Fixed | The ordering assertion remains absent. |
| Review 9 F3. Excessive suppression guarantee | Fixed | The matching fields and runtime controls remain accurately bounded. |
| Review 9 F4. Superseded passing evidence | Fixed for the planned round | Historical results are identifiable. Fresh results are required before sealing. |
| Review 9 observation. Obsolete preset interface | Fixed | Both root includes remain correctly described. |
| Review 9 observation. Obsolete CUDA explanation | Fixed | The toolkit-only execution scope is explicit. |
| Review 10 B1. Unchecked build type and Release flags | Fixed | The preset claim covers inherited names and explicit table entries. |
| Review 10 B2. Incomplete suppression matching explanation | Fixed | All three matching fields and the possibility of suppressing genuine IMCE leaks are documented. |
| Review 11 B1. Extra suppression entries can escape the check | Fixed | Exact hexadecimal comparison rejects the bracket-bearing counterexample and every other additional byte. |
| `ab0997a` B1. CUDA installation is never tested | Fixed | A separate CUDA-enabled installation is built and consumed. |
| `ab0997a` B2. Both consumers allegedly use the installation | Fixed | The claim distinguishes installed and source-tree consumption. |
| `ab0997a` B3. Consumers allegedly execute on the GPU | Fixed | Host execution and the absence of GPU computation are explicit. |
| `834c47b` B1. CUDA component configurations omit the outer build type | Fixed | Both requests use `_probe` and verify the relocated `IMCE_DIR`. |
| `834c47b` B2. Prefix matches accept different CUDA targets and libraries | Fixed | Both static-variant controls remain intact. |
| `bde223c` B1. Configuration statement incorrectly covers the preset test | Fixed | The installation claim explicitly distinguishes the six preset configurations. |
| `bde223c` B2. Conditional export entries satisfy the whole-entry check | Fixed for the reported counterexample | The new conditional-group control produces `UNSUPPORTED`. The broader rejection guarantee has a separate defect below. |
| Architecture forwarding | Fixed | The initial cache file preserves architecture lists. |
| Link command isolation | Open, non-blocking | The committed consumer has no additional library-bearing shell command on its link line. |
| Shared-library version wording | Fixed | The claim now allows repeated numeric suffixes. |
| Acceptance wording concerning a clean prefix | Open, non-blocking | The detailed claim explains the actual sequence. |
| FFTW wording | Fixed | The claim identifies the FFTW-enabled build as the installation exception. |
| Test documentation concerning shared fixtures | Fixed in substance | The shared scratch root and installation are now described. A minor count issue remains below. |
| New B1. Unsupported generator expressions can escape inspection | Open | The property extraction can stop at an escaped quotation mark before reaching the unsupported expression. |

## Blocking finding

### B1. The export matcher can accept a property containing an unsupported generator expression

`research/claims/CLM-PACKAGE-INSTALL.yaml:128–133`  
`tests/package/package_test.cmake:258–265,317–325`

The revised claim expressly says an exported property holding **any** generator expression other than `$<LINK_ONLY:target>` is refused.

The new matcher checks the residual characters after replacing `LINK_ONLY` expressions. That addresses the previous conditional-group counterexample. However, the preceding extraction uses `([^\"]*)`, which stops at the first quotation mark, including an escaped quotation mark within the serialized CMake string.

**Failing scenario.** Consider the following `INTERFACE_LINK_LIBRARIES` value in the generated targets file, with the five required targets followed by a quoted linker argument and a Debug-only dependency.

```cmake
INTERFACE_LINK_LIBRARIES "CUDA::cudart;CUDA::cublas;CUDA::cusolver;CUDA::cusparse;CUDA::cufft;-L\"/usr/lib\";\$<\$<CONFIG:Debug>:CUDA::cufft>"
```

The escaped quotation marks are part of the quoted property value. The matcher nevertheless terminates its capture at the first one, immediately after `-L\`.

Consequently:

1. All five required CUDA entries survive in the captured prefix.
2. The unsupported conditional expression never reaches the residual-character check.
3. All five `IN_LIST` assertions succeed.
4. The Release consumer can still link all five CUDA libraries and run successfully.

The conditional-group control at lines 288–292 does not exercise this case.

This contradicts the newly added rejection guarantee. The defect concerns the parser operating on the generated CMake representation, independently of whether the current trial's property happens to contain escaped quotation marks.

**Fix.** Read `INTERFACE_LINK_LIBRARIES` from the imported `IMCE::foundation` target in the consumer or component configuration using `get_target_property()`. Validate the complete resulting value, accepting complete literal targets and complete `LINK_ONLY` entries. Alternatively, make the serialized-property extraction reject escaped quotation marks or any unsupported serialization before membership is tested. Add a negative control with the five required entries followed by an escaped quotation mark and an unsupported expression.

If the intended guarantee is confined to the demonstrated conditional-group control, narrow the claim accordingly and describe the accepted serialized-property format explicitly.

## Non-blocking observations

- **Whole-wrapper matching.** `tests/package/package_test.cmake:261` replaces matching substrings anywhere within an entry. For example, `CUDA::cu$<LINK_ONLY:fft>` becomes `CUDA::cufft`. This evaluates to the expected link name, although the original entry is neither a literal target nor a complete wrapper around that target. Anchoring the wrapper comparison per entry would make its syntax agree precisely with the implementer's description.
- **Link command isolation.** `tests/package/package_test.cmake:364–379` examines one matching Ninja output line. A future compound shell command on that line could contribute unrelated library arguments. The committed consumer presents no such counterexample.
- **Acceptance wording.** `research/contexts/CTX-F-PACKAGE.yaml:17–19` still allows “from a clean prefix” to be read as applying directly to `add_subdirectory`. The detailed installation claim correctly explains that the source-tree consumer builds and runs before its IMCE subdirectory is installed into a clean prefix.
- **Test registration comment.** `tests/package/CMakeLists.txt:5–6` says most steps configure and build nested projects. Five of the twelve CPU steps do both (`install`, `old_route`, `find_package`, `subdirectory`, `headers`). The CUDA configuration adds a sixth such step out of thirteen. “Several configure and build nested projects” would be accurate.
- **Preset test comment.** `tests/package/package_test.cmake:542–544` still assigns CUDA configuration to the device round. The current claim assigns it to the toolkit round.
- **Default options wording.** `research/claims/CLM-PACKAGE-INSTALL.yaml:46–48` would be more precise with “default IMCE provider options.” The common arguments explicitly forward the dependency-cache path and set the documentation and warning options. The latter two match their project defaults.
- **Suppression fixture comment.** `tests/package/package_test.cmake:746` mentions the ASan abort. The assertion checks failure and the leak diagnostic without distinguishing abort from another nonzero termination. The claim itself correctly describes the weaker observable condition.
- **Report whitespace.** `git diff --check` reports four trailing-space occurrences in the newly committed preceding review report. They are Markdown hard line breaks and have no bearing on the package implementation or its evidence.

## Records and verification

The generated brief's subject matches the requested digest. HEAD is `d36325c6c2f925ff1fe3f4efd0956f33bcf060af`.

The requested range contains one commit. Its changes are confined to the PACKAGE installation claim, its test registration and implementation, and the preceding review report. No existing test was weakened. The new conditional-group expectation is independent of the export implementation. I found no ownership, layer or engine-invariant violation.

The committed review 11 report's SHA-256, subject, reviewed commit, failing verdict and run-log entry agree with `EVD-PACKAGE-REVIEW-11`.

The baseline files contain the claimed 159 headers and 461 symbols. Their regression-snapshot provenance is explicit. Both refusal controls and the independent preset table remain intact.

The four historical CPU evidence records each report eleven passing package tests. The stated toolkit trial is unrecorded and has not been counted as evidence.

The brief identifies the following outstanding work before gluing:

- Fresh CPU and toolkit results covering the current claim specifications.
- Re-verification of BUILD and ARCH-TESTS.
- Fresh integration evidence explicitly naming `cmake`.
- Recording of the three outstanding PACKAGE review reports and resolution of the three unpinned EXEC-MODEL reports.
- Claim resealing after the required evidence is available.

The revised PACKAGE scope requires no GPU computation record.

Reviewed `git diff bde223c..d36325c6c2f9`, its commit message, the generated brief, acceptance items, implementation, tests and records by inspection. No project build or CTest execution was performed.

VERDICT: return
