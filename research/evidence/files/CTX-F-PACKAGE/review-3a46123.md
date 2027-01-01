SUBJECT: f9ff30b8c7656d7095cca0c861e2c0262ffbd9f3def7eaaded788dcb37cce474

Reviewer: codex (codex exec --sandbox read-only, reasoning effort medium; it wrote none of the node). Local paths are shortened to <repo> and <home>.

## Findings ledger

| Previous finding | State | Assessment |
|---|---|---|
| 1. Preset fixture breaks layering | Fixed | The fixture remains within the excluded scratch directory. |
| 2. UBSan and coverage flags rejected | Fixed | The accepted flags remain unchanged. |
| 3. Component build type omitted | Fixed | Component configurations receive the outer build type. |
| 4. Incomplete provider coverage | Fixed | Individual and combined cases cover all eight providers. |
| 5. Insufficient preset verification, including review 2 blocker 1 | Fixed | Independent member comparisons remain intact. |
| 6. False-valued component names | Fixed | Both regression cases remain intact. |
| Review 2 blocker 2. All-layers provider results | Fixed | All eight absent providers are checked. |
| CMake version attribution | Fixed | Corrected attribution remains intact. |
| Opt-in route, CUDA deferral and baselines | Fixed | The default installation route, toolkit scope and baseline checks agree. |
| Ownership and outstanding evidence | Fixed for ownership | Fresh execution evidence remains outstanding. |
| Review 4 blocker 1. Incorrectly reported passing package tests | Fixed for the planned round | Twelve CPU and thirteen toolkit tests are registered. |
| Review 5 blocker 1. Incorrect UBSan trial commit | Fixed | The unsupported attribution remains absent. |
| Review 9 F1. Incorrect installation matrix | Fixed | The 23 default requests and dependency-discovery description agree. |
| Review 9 F2. Reversed compiler flag ordering | Fixed | The ordering assertion remains absent. |
| Review 9 F3. Excessive suppression guarantee | Fixed | The matching fields and runtime controls remain accurately bounded. |
| Review 9 F4. Superseded passing evidence | Fixed for the planned round | Historical results are identifiable. Fresh results are required before sealing. |
| Review 9 observation. Obsolete preset interface | Fixed | Both root includes remain correctly described. |
| Review 9 observation. Obsolete CUDA explanation | Fixed | Toolkit-only execution is explicit. |
| Review 10 B1. Unchecked build type and Release flags | Fixed | The preset claim covers inherited names and explicit table entries. |
| Review 10 B2. Incomplete suppression matching explanation | Fixed | All three matching fields and the possibility of suppressing genuine IMCE leaks are documented. |
| Review 11 B1. Extra suppression entries can escape the check | Fixed | Exact hexadecimal comparison rejects the bracket-bearing counterexample and every additional byte. |
| `ab0997a` B1. CUDA installation is never tested | Fixed | A separate CUDA-enabled installation is built and consumed by the proposed test. |
| `ab0997a` B2. Both consumers allegedly use the installation | Fixed | The claim distinguishes installed and source-tree consumption. |
| `ab0997a` B3. Consumers allegedly execute on the GPU | Fixed | Host execution and the absence of GPU computation are explicit. |
| `834c47b` B1. CUDA component configurations omit the outer build type | Fixed | Both requests use `_probe` and verify the relocated `IMCE_DIR`. |
| `834c47b` B2. Prefix matches accept different CUDA targets and libraries | Fixed | Both static-variant controls remain intact. |
| `bde223c` B1. Configuration statement incorrectly covers the preset test | Fixed | The installation claim distinguishes the six preset configurations. |
| `bde223c` B2. Conditional export entries satisfy the whole-entry check | Fixed | The conditional-group control produces `UNSUPPORTED` by inspection. |
| Architecture forwarding | Fixed | The initial cache file preserves architecture lists. |
| Link command isolation | Open, non-blocking | The committed consumer has no additional library-bearing shell command on its link line. |
| Shared-library version wording | Fixed | Repeated numeric suffixes are covered. |
| Acceptance wording concerning a clean prefix | Open, non-blocking | The detailed claim explains the actual sequence. |
| FFTW wording | Fixed | The FFTW-enabled build is identified as the installation exception. |
| Test documentation concerning shared fixtures | Fixed | The shared scratch root and installation are described accurately. |
| `d36325c` B1. Unsupported generator expressions can escape inspection | Fixed | The capture-ending backslash is rejected, the reported example has a negative control, and the claim is narrowed. |
| `d36325c` observation. Whole-wrapper matching | Fixed | The `LINK_ONLY` expression is anchored per entry and the partial-wrapper control is present. |
| `d36325c` observation. Test registration comment | Fixed | “Several” accurately describes the nested builds. |
| `d36325c` observation. Preset test comment | Fixed | The comment assigns CUDA configuration to the toolkit record. |
| `d36325c` observation. Default options wording | Fixed | The claim now specifies default IMCE provider options. |
| `d36325c` observation. Suppression fixture comment | Open, non-blocking | The comment mentions abort while the assertion checks failure and the diagnostic. |
| `d36325c` observation. Report whitespace | Open, non-blocking | The newly committed report contains one Markdown hard line break flagged by Git. |

## Blocking findings

None.

The revised `link_entries()` at `tests/package/package_test.cmake:261–281` addresses the previous counterexample directly. A capture ending at an escaped quotation mark retains a trailing backslash, which causes the function to return `UNSUPPORTED` before target membership is evaluated.

The per-entry expression accepts a complete `LINK_ONLY` wrapper with a nonempty name excluding `$`, `<`, `>` and `;`. The residual-character check rejects the conditional group and partial wrapper.

The controls at lines 298–320 independently exercise the static target, conditional group, escaped quotation mark, partial wrapper and static archive. The five positive target assertions and five positive library-name assertions remain intact.

The revised statement in `research/claims/CLM-PACKAGE-INSTALL.yaml:129–136` limits the parser description to the serialization used for this export and identifies the demonstrated refusal cases. The earlier universal generator-expression guarantee has been removed. I found no remaining contradiction between this bounded claim and the implementation in the specified environment.

## Non-blocking observations

- **Link command isolation**, `tests/package/package_test.cmake:388–404`. The matcher examines a complete Ninja output line. An additional shell command on that line could contribute unrelated library arguments. The committed consumer has no such additional command.
- **Clean-prefix wording**, `research/contexts/CTX-F-PACKAGE.yaml:17–19`. A1 still permits a reading under which `add_subdirectory` consumes an installed prefix. The detailed installation claim accurately describes the source-tree consumer followed by installation into a clean prefix.
- **Suppression fixture comment**, `tests/package/package_test.cmake:770,847–857`. The comment mentions the ASan abort. The assertion requires failure and the leak diagnostic without distinguishing the termination mechanism. The claim correctly describes the observable condition.
- **Parser scope**, `tests/package/package_test.cmake:254–280`. The matcher is specific to the generated property layout and CMake list representation. Its literal-entry branch accepts ordinary strings without validating a complete CMake target-name grammar. The narrowed claim and committed export do not require a general-purpose parser.
- **Report whitespace**, `research/evidence/files/CTX-F-PACKAGE/review-d36325c.md:49`. `git diff --check` reports one trailing-space occurrence used as a Markdown hard line break. It has no bearing on the review’s substance or package behavior.

## Records and verification

The generated brief's subject matches the requested digest. HEAD is `3a46123fe87573028a2218458535d46be8098a83`.

The requested range contains one commit. Its changes are confined to the PACKAGE installation claim, test registration, test implementation and preceding review report. No existing test was weakened. The new negative expectations are independent of the export implementation. I found no ownership, layer or engine-invariant violation.

A1 retains installation, relocation, both consumer routes, component discovery and refusal checks, and CUDA-enabled installation and host linking. A2 retains the independent preset table, suppression controls, header and symbol baselines and their refusal controls. The baseline files contain the claimed 159 headers and 461 symbols.

The committed review 11 report's SHA-256, subject, reviewed commit, failing verdict and run-log entry agree with `EVD-PACKAGE-REVIEW-11`. The later `d36325c` report supplies the immediate preceding export-matcher finding and remains unpinned.

The four historical CPU records each report eleven passing package tests. Neither queued toolkit trial counts as current execution evidence.

The following remain outstanding before gluing.

- Fresh CPU and toolkit results covering the current claim specifications.
- Re-verification of BUILD and ARCH-TESTS.
- Fresh integration evidence explicitly naming `cmake`.
- Recording of the four unpinned PACKAGE reports and resolution of the three unpinned EXEC-MODEL reports.
- Recording this review and resealing the claims after the required evidence is available.

The revised PACKAGE scope requires no GPU computation record.

Reviewed `git diff d36325c..3a46123fe875`, its commit message, the generated brief, acceptance items, implementation, tests and records by inspection. No project build or CTest execution was performed. Acceptance applies to the reviewed content. Execution evidence and glue remain pending.

VERDICT: accept
