SUBJECT: 79344e7bc4be6cc9d73597a3b77a556d36fe7b87817d88926a93708cfead7e49

Reviewer: codex (codex exec --sandbox read-only, reasoning effort medium; it wrote none of the node). Local paths are shortened to <repo> and <home>.

## Findings ledger

| Finding | State |
|---|---|
| F1. Historical manifest integrity | Fixed |
| F2. Legacy structural comparison | Fixed |
| F3. Legacy directory exports | Fixed |
| F4. Premature gate latches | Fixed under the previous scope |
| F5. Historical cover identity | Fixed |
| F6. Untracked files through links | Fixed under the narrowed claim |
| F7. Legacy reviews after reruns | Fixed under the narrowed claim |
| F8. Integration evidence freshness | Fixed |
| F9. Independent compatibility expectations | Fixed |
| F10. Bookkeeping performance check | Fixed |
| F11. Export views discard extension content | Fixed |
| F12. Export views conceal missing inputs | Fixed |
| F13. Legacy subject reconstruction truncates valid candidates | Fixed |
| F14. Integration freshness tests conflate rejection reasons | Fixed for the claimed refusal behavior |
| F15. Review-subject regression coverage | Fixed |
| F16. Excluded files affect the digest through tracked links | Fixed |
| F17. Legacy reviews authorize unreviewed failure retirements | Fixed |
| F18. Invalid named successor accepted alongside an ordinary rerun | Fixed |
| F19. Incorrect count of affected contexts | Fixed by appended clarification |
| F20. Autodev runner shutdown | Fixed |
| F21. Clone-equivalence tests bypass affected health calculation | Fixed |
| F22. Runner lock scoped to a queue directory | Fixed under the documented production configuration |
| F23. Interrupted commands overlap retries | Fixed under the narrowed claim |
| F24. Distinct queued executions resolve the same failure | Fixed |
| F25. Release history accepts clone-local revision names | Fixed |
| F26. Ledger accepts malformed content | Fixed for the reported cases |
| F27. Retry records interrupted output | Fixed |
| F28. Unreachable annotated tag authorizes release history | Fixed |
| F29. Ledger accepts invalid repository paths | Fixed |
| F30. Cross-home runner submissions | Fixed |
| F31. Tag-object ledger entry authorizes historical review | Fixed |
| F32. Cross-home result discovery coverage | Fixed |
| F33. Unencodable commit crashes ledger handling | Fixed |
| F34. Conflicting duplicate ledger entries become usable | Fixed |
| F35. Malformed repeated ledger keys survive regeneration | Fixed |
| F36. Disproved ledger entries survive regeneration | Fixed |
| F37. Valid project-file edit invalidates CTX-OS claims | Fixed under the ownership qualification |
| F38. Context references bind plan data | Fixed under the narrowed contract |
| F39. Tested symbolic links bind plan data | Fixed by refusal at seal |
| F40. Export views bind plan data through linked parents | Fixed for declared exports |
| F41. Non-normal plan-data seal keys | Fixed |
| F42. Export route-binding regression | Withdrawn. The second lead decision excludes indirect spellings. |
| F43. Intermediate links conceal plan-data references | Fixed |
| F44. Absolute plan-data references escape refusal | Fixed |
| F45. Validation accepts linked exports | Fixed |
| F46. Prohibited default exports | Fixed |
| F47. Seal-key validation falls short of refusal rule | Fixed |
| F48. Export normal-form regression coverage | Fixed for declared exports |
| F49. Recording and sealing refusal coverage | Fixed |
| F50. Positive control no longer exercises sealing | Fixed |
| F51. Declared-input sealing refusal coverage | Fixed |
| F52. Legacy-source exception accepts newly malformed records | Fixed |
| F53. Deletable output enters material input hashes | Fixed for both reported scenarios |
| F54. Queue output escapes its required directory | Fixed for the reported scenarios |
| F55. Recording accepts tracked raw output | Fixed |
| F56. Decision documents authorize whole-tree gates | Fixed |
| F57. Moved fixtures weaken exclusion regressions | Fixed |
| F58. Raw-output independence coverage | Fixed for the reported scenarios |
| F59. Gate-output directory accepted as a source | Fixed |
| F60. Overlap checks depend on deletable raw output | Fixed under the link-free operand contract |
| F61. Raw-output export test declares no export | Fixed |
| F62. Link regression omits link-text sensitivity | Fixed |
| F63. Unsupported overlap operand and missing digest control | Fixed |
| F64. Existing dependency-file reviews cease to count | Fixed for the reported version-2 subjects |
| F65. Missing providers list accepted | Fixed |
| F66. Dependency validation reads raw output through a link | Fixed |
| F67. Intermediate-counterexample prompt coverage | Fixed |
| F68. Unknown provider consumers accepted as known prefixes | Fixed |
| F69. Earlier review subjects lose dependency compatibility | Fixed |
| F70. Merge-introduced dependency versions omitted | Fixed under the narrowed history contract |
| F71. Merge regression omits historical tested-input compatibility | Fixed |
| F72. Git cleanliness does not establish tested-byte equality | Fixed |
| F73. Remote results bind different specifications or prerequisites | Fixed |
| F74. Remote commands change their own tested inputs | Fixed at the runner boundary |
| F75. Missing final newline loses command status | Fixed |
| F76. Parallelism omission contradicts claim | Fixed by revised contract and omission test |
| F77. Runner-failure expectations derived from implementation | Fixed |
| F78. PATH and parallelism coverage | Fixed |
| F79. Refusal regressions omit execution checks | Fixed for local refusals |
| F80. Dependency copy changes active cache outside lock | Fixed for the reported scenarios |
| F81. Runner launch failures escape failure protocol | Fixed for the reported launch errors |
| F82. Closing status indistinguishable from command output | Fixed |
| F83. Digest-mismatch tests omit execution checks | Fixed |
| F84. Failing-copy regression coverage | Fixed |
| F85. Diagnostic decoding escapes the 255 protocol | Fixed |
| F86. Existing positive and log assertions removed | Fixed |
| F87. Unstartable-copy regression coverage | Fixed |
| F88. Round 141 records lack the required runner provenance | Fixed by replacement evidence in round 144 |
| F89. Fresh configuration check accepts unrelated arguments | Withdrawn. The lead-directed contract removes command validation. |
| F90. Configure-environment coverage and flags-only validation | Fixed under the revised assignment contract |
| F91. Alternate pin file bypasses the repository toolchain | Fixed |
| F92. Conflicting duplicate pin declarations are silently accepted | Fixed in the implementation. See F107 for regression coverage. |
| F93. Device header probes execute outside the wrapper | Fixed under the revised toolchain-probe contract |
| F94. Device selection and GPU identification succeed despite failed queries | Fixed for the reported query failures |
| F95. GPU sampling tests do not establish three-sample selection | Fixed |
| F96. Wrapper diagnostics disclose the wrapper path | Fixed for the claimed log fixtures |
| F97. Pin refusal tests omit required execution checks | Fixed for execution prevention |
| F98. Pin-file expectations depend on the implementation constant | Fixed |
| F99. Command assignments override the recorded configuration environment | Withdrawn. The command now controls its use of exported values. |
| F100. Non-configuration CMake modes satisfy the fresh-configuration check | Withdrawn. CMake invocation classification was removed. |
| F101. Claimed eval refusal lacks a regression case | Withdrawn. The claim no longer promises eval refusal. |
| F102. Contradictory GPU samples and incomplete identity fields are accepted | Fixed for the reported inputs. See F104 for the new transport defect. |
| **F103. Wrapper diagnostics can satisfy a device tool's version pin** | **Open for wrapper standard output. Standard error is fixed.** |
| **F104. GPU query transport can bypass output validation** | **New, open** |
| **F105. Device tests do not establish that host pins are checked inside the wrapper** | **New, open** |
| **F106. The no-output pin regression emits a newline** | **New, open** |
| **F107. Duplicate-pin regressions no longer establish all claimed levels independently** | **New, open** |
| **F108. The runner still inspects command text for header probes** | **New, open against the literal revised claim** |

## Blocking findings

### F103 — Wrapper standard output can still satisfy a tool's pin

**Files** — `tools/imce_os/remote.py:461–470`, `tests/os/test_remote.py:749–753,861–870`, `research/claims/CLM-OS-REFUSALS.yaml:153–158,167–173`, `docs/OS.md:454–458`.

The new implementation correctly separates standard error from the captured output and checks the probe's exit status. The previous standard-error counterexample is repaired.

The remaining problem is that the captured standard output belongs to the wrapper process and anything it executes.

```sh
v=$(<wrapper> <tool> <probe> ...)
```

The exact-line comparison cannot distinguish a line printed by the wrapper from one printed by the tool.

Consider a wrapper that announces the configured toolkit on standard output when launching the compiler.

```sh
if [ "$1" = imce-fake-nvcc ]; then
    echo "Cuda compilation tools, release 12.9, V12.9.86"
fi
exec "$@"
```

Suppose the compiler itself successfully prints only:

```text
Cuda compilation tools, release 13.3, V13.3.73
```

The captured output contains the exact required line. `grep -Fxq` succeeds, the header records a successful pin check, and the command can execute.

This violates the requirement that the **tool's** standard output contain the pinned line and that a device pin the tool does not print prevent execution. The wrapper's standard output is unrestricted by the committed contract.

**Fix:** Perform the probe invocation, output capture, exit-status check and exact-line comparison inside a wrapped helper. Leave the wrapper's own output outside the comparison. Add a mismatched-tool regression where the wrapper emits the exact expected line on standard output only for that tool, checking exit 255, the mismatch diagnostic and absence of execution.

### F104 — The GPU query transport can bypass the new validators

**Files** — `tools/imce_os/remote.py:288–298,324–331,426–439`, `tools/imce_os/cli.py:319–324,433–438,458`, `tests/os/test_remote.py:678–721,814–837`, `research/claims/CLM-OS-REFUSALS.yaml:162–173`.

The pure functions reject the reported malformed inputs, but the shell and CLI can change or interpret those inputs before the validators receive them.

There are two distinct failing scenarios.

**Trailing blank rows disappear.**

The selection table explicitly requires refusal of a sample ending in an extra blank row. The host script captures each sample using Bash command substitution, which removes every trailing newline.

For example, the third query returns the following bytes:

```text
0, 0, 0\n\n
```

`select_gpu` called directly on those bytes rejects the blank row. The host script passes `0, 0, 0` instead. With two earlier idle samples, the runner accepts GPU 0.

The same happens to identity output containing a valid row followed by an additional blank row.

**Identity output can be interpreted as a CLI option.**

Suppose sampling selects GPU 0 and the identity query exits successfully with this malformed output:

```text
--help
```

The generated invocation becomes:

```sh
tools/imce-os --root . remote gpu-identity 0 --help
```

The remote subparser handles `--help` and exits successfully before `gpu_identity` is called. The shell's `|| fail` does not run. The help text becomes the purported GPU identity, and the command can proceed.

The new pure-function tests do not exercise either transport behavior. Both contradict the runner's claimed handling of malformed query output.

**Fix:** Preserve query output through validation, including trailing blank rows, and pass it as data that cannot become a CLI option. A host-side helper reading query output directly, or temporary files read by the helper, would address both issues. Add fake-SSH regressions for a trailing blank sample row, a trailing blank identity row and identity output `--help`. Require exit 255, an appropriate diagnostic and absence of command execution.

### F105 — Device tests cannot distinguish host pin checks inside and outside the wrapper

**Files** — `tests/os/test_remote.py:71–73,735–743,782–796,847–870`, `tools/imce_os/remote.py:249–266,461–470`, `research/claims/CLM-OS-REFUSALS.yaml:153–158,167–169`.

The implementation currently wraps all mandatory pin checks. The new fixtures do not establish that property for the host pins.

The fixture gives `imce-fake-cc` the same pin under both `host` and `device`. Its `-dumpfullversion` probe prints `15.2.0` both inside and outside the wrapper.

Consequently, a regression that checks host pins outside the wrapper and device pins inside it passes the current device assertions. A regression that omits the host table entirely on device runs also retains a successful `imce-fake-cc` header entry through the duplicate device declaration.

The distinguishable `g++` and `nvcc` header probes establish the ordinary header behavior. Neither establishes where the mandatory host pin runs.

**Fix:** Give the host table a tool absent from the device table. Make its pinned probe return the correct result only inside the wrapper, with a different value outside. Add the inverse case where the inside result is wrong and the outside result is correct, requiring exit 255 and no execution. A wrapper invocation assertion for that host-only probe would provide additional direct coverage.

### F106 — The claimed no-output regression actually emits a blank line

**Files** — `tests/os/test_remote.py:96–105,560–572`, `research/claims/CLM-OS-REFUSALS.yaml:155–157`.

The pin-output table includes an empty string as its purported no-output case.

```python
for n, dump in enumerate((..., "15.2", "")):
```

The fixture implements the probe using:

```sh
echo ''
```

That writes one newline to standard output. It does not produce an empty byte stream.

The current shell capture normalizes both cases to an empty variable, so the present implementation refuses both. The test nevertheless does not exercise the expressly claimed no-output probe. This distinction also matters if the pin capture is moved into a helper to repair F103.

**Fix:** Add a fake probe whose body exits successfully without writing anything, for example `#!/bin/sh\nexit 0\n`. Retain the blank-line case separately. Assert the pin mismatch, exit 255 and absence of execution.

### F107 — Duplicate-pin regressions lose independent coverage at the nested field level

**Files** — `tests/os/test_remote.py:595–630`, `tools/imce_os/remote.py:225–246,254–260`, `research/claims/CLM-OS-REFUSALS.yaml:150–152`.

The implementation's duplicate-object hook is correct. The revised tests do not independently establish its operation at every claimed level.

The sole duplicate-field fixture contains:

```json
{
  "version": "15.2.0",
  "version": "14.1.0",
  "probe": ["-v"],
  "line": "15.2.0"
}
```

Ordinary last-value-wins JSON decoding produces a pin whose version is `14.1.0` and whose line is `15.2.0`. The independent version-in-line check rejects it even if duplicate detection at this level is broken.

A decoder that detects duplicate table and tool names while silently accepting duplicate pin fields therefore passes all the current malformed-file assertions.

The previous conflicting duplicate-tool fixtures in both orders have also been replaced by identical duplicate declarations. The revised contract still promises refusal of a repeated name at any level.

**Fix:** Add duplicate nested-field fixtures whose surviving object would otherwise be valid. Identical repeated version fields suffice to isolate duplicate detection. Also retain conflicting duplicate tool declarations in both orders using individually valid pin objects. Require a duplicate-specific diagnostic, no SSH and no raw log.

### F108 — The literal statement that the runner does not inspect the command is false

**Files** — `tools/imce_os/remote.py:385–386,451–452`, `tests/os/test_remote.py:527–535`, `research/claims/CLM-OS-REFUSALS.yaml:142–148`.

The configuration parser has been removed as directed. The runner still examines command text with a regular expression to discover additional versioned compiler executables for its header.

For example, consider:

```sh
echo 'gcc-15'
```

If `gcc-15` exists on the host, the runner identifies it from the quoted text and invokes its `--version` probe before executing the command. The command itself merely prints a string.

The positive test without `--fresh` establishes that the old fresh-configuration restriction has gone. It cannot establish the broader statement that the runner does not inspect command text.

This is a claim-description discrepancy. It does not justify restoring the removed command parser.

**Fix:** State precisely that `--configure-env` validates only its assignments and imposes no command-syntax or fresh-configuration requirement. Retain the existing compiler discovery if desired. A positive control containing shell syntax alongside a valid assignment would further demonstrate the intended freedom.

## Acceptance and claims

| Acceptance | Claim | Assessment |
|---|---|---|
| A1 | CLM-OS-VALID | Existing coverage retained. Fresh evidence pending. |
| A2 | CLM-OS-REFUSALS | Return. The revised runner claim still exceeds the implementation and regression coverage. |
| A3 | CLM-OS-CI | Existing coverage retained. Committed workflow unchanged. |

### A1 — Validation

The uncovered-module regression remains at `tests/os/test_imce_os.py:233–237`.

The claim-input, context-reference, export and seal-key validation regressions remain at `tests/os/test_plan_data.py:166–283`.

The incremental range changes neither those implementations nor those tests.

### A2 — OS suite and refusal behavior

The original five acceptance scenarios retain their existing coverage.

| Scenario | Location in `tests/os/test_imce_os.py` |
|---|---:|
| Uncovered module | 233 |
| Self-review | 474 |
| Incompatible overlap | 522 |
| Stale claim after an output change | 537 |
| Oversized brief | 2651 |

The following repairs are substantiated by the committed changes.

- The configuration option validates its four permitted names, duplicate assignments and option-list syntax. The fake CMake captures independently specified values during configuration and build.
- The positive configuration test without `--fresh` establishes the revised responsibility for cache creation.
- The pin source remains fixed to committed `cmake/toolchain.json`. The alternate-file and working-tree regressions use independently specified expected values.
- Each pin requires the three declared fields, valid probe arguments and a line containing its version. The implementation uses duplicate-aware JSON decoding.
- Exact-line matching rejects the tested longer and shorter versions, added spaces, mismatched versions and standard-error-only matches. A failing tool that prints the correct line is refused.
- The ordinary `g++` and `nvcc` header probes now have distinguishable inside and outside fixtures. The module documentation explicitly separates host metadata from wrapped toolchain queries.
- The GPU selection tables exercise individually decisive first, second and third samples, the inclusive 512 MiB boundary, utilization without memory use, unsorted numeric indices, restricted selection and inconsistent GPU sets.
- The GPU identity tables exercise absent fields, blank names, incomplete driver versions, multiple rows and the wrong index.
- The former adjustable memory threshold is removed. The device regressions exercise attempts to admit a busy GPU through the old environment variable and through explicitly naming the GPU.
- The expanded redaction test checks a recognizable wrapper directory and remote root across the four claimed logs.

The expected GPU choices, identity strings, tool output lines and failure status are specified independently of the implementation constants.

I treated removal of the fresh-command refusal cases and configurable-threshold cases as consequences of the explicitly directed contract changes. The remaining coverage deficiencies are identified above.

### A3 — CI

The committed `.github/workflows/ci.yml` remains unchanged. Its SHA-256 is `f0e4195aec2d9f19cd65acbaaa4f6523bba4403b1b8dfb3213dafde77611db48`.

Lines 8–52 retain milestone triggers, draft exclusion, full-history checkout, validation, OS tests, overlap checks and stale-claim reporting. The independent workflow assertions remain at `tests/os/test_imce_os.py:2836–2862`.

## Scope and review integrity

I read `AGENTS.md` first, read `docs/OS.md`, generated the requested brief and confirmed its review subject and HEAD `5ef5e6fa0159f234cd3fcae9c509299f317a32be`.

The incremental range `ef6cde30f6d2..5ef5e6fa0159` contains two commits.

| Commit | Contribution |
|---|---|
| `211b48a` | Previous independent review, evidence record and run-log entry |
| `5ef5e6f` | Runner, CLI helpers, regression tests, revised claim and documentation |

All eight changed paths belong to CTX-OS outputs or its own research records. There are no engine-layer changes, new dependency declarations or alterations to engine invariants. None of the blocking findings depends on numerical range or intermediate overflow.

The previous report's SHA-256 is `5e5064fa62241d50efba9811bceb85c893bdb840393f291498d79fb890afabcb`, matching `research/evidence/EVD-OS-REVIEW-147.yaml:11`. Its subject, reviewed commit, failing verdict and three supported claims agree with the recorded review and appended run-log event.

I found no incremental reason to reopen F1–F88. Their ledger dispositions retain the previous scope qualifications.

## Non-blocking observations

- **Production pin file.** `cmake/toolchain.json` is absent from the reviewed commit. The current working tree contains an untracked version belonging to the pending CTX-BUILD work. The runner intentionally reads committed content, so this review establishes no production pin compatibility for that future file.
- **Direct helper argument validation.** `remote.select_gpu` at `remote.py:308–311` converts `only` with `int()` without independently validating it. The CLI and runner settings validate the value before calling the helper. The current claimed selection table uses valid index strings.
- **Root-level wrapper path.** `remote.py:518` exempts a wrapper directory equal to `/` from replacement. A wrapper installed directly under `/` could therefore disclose its pathname. The revised claim limits its redaction assertion to the four tested logs, whose wrapper has a distinct directory.
- **Sampling interval.** The one-second delays remain implemented at `remote.py:426–429`. The revised claim promises three samples without claiming measured timing coverage.
- **Pending recorded evidence.** The generated brief reports stale claims and the previous returning review. The disclosed cascade has not produced replacement test evidence. I have treated this as the stated pre-evidence review stage.
- **Concurrent working-tree changes.** Build configuration, environment documentation and other CTX-BUILD work exist outside the reviewed commit. I excluded those changes from this incremental judgment.
- **Review execution.** I wrote none of this node. I did not build the project, run CTest, execute the OS suite or initiate a remote run. The reported 44 passing local tests are implementer-provided and were not independently reproduced.

The return is based on the remaining A2 implementation and coverage discrepancies, particularly the ability to accept a tool's pin from wrapper output and to bypass GPU identity validation during CLI transport.

VERDICT: return
