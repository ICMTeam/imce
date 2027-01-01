SUBJECT: d2409c43032b135260c156f449a8c7f9fd7f625cb715bbfb59eb774254d54d9f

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
| F49. Recording and sealing refusal coverage weakened | Fixed |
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
| **F89. Fresh configuration check accepts unrelated arguments** | **Open** |
| F90. Configure-environment coverage and flags-only validation | Fixed for the revised option syntax |
| F91. Alternate pin file bypasses the repository toolchain | Fixed |
| F92. Conflicting duplicate pin declarations are silently accepted | Fixed |
| **F93. Device header probes execute outside the wrapper** | **Open under the expanded every-probe claim** |
| F94. Device selection and GPU identification succeed despite failed queries | Fixed for the reported query failures |
| **F95. GPU sampling tests do not establish three-sample selection** | **Open for the first and third samples and lowest-index ordering** |
| F96. Wrapper diagnostics disclose the wrapper path | Fixed |
| F97. Pin refusal tests omit required execution checks | Fixed for execution prevention |
| F98. Pin-file expectations depend on the implementation constant | Fixed |
| **F99. Command assignments override the recorded configuration environment** | **New, open** |
| **F100. Non-configuration CMake modes satisfy the fresh-configuration check** | **New, open** |
| **F101. Claimed eval refusal lacks a regression case** | **New, open** |
| **F102. Contradictory GPU samples and incomplete identity fields are accepted** | **New, open** |
| **F103. Wrapper diagnostics can satisfy a device tool's version pin** | **New, open** |

## Blocking findings

### F89 — Newlines allow an unrelated command to supply `--fresh`

**Files** — `tools/imce_os/remote.py:297–322,442`, `tests/os/test_remote.py:496–510`, `research/claims/CLM-OS-REFUSALS.yaml:145–151`.

The new parser correctly refuses the previously reported comment and `&& echo --fresh` examples. However, `command.split()` treats a newline as ordinary whitespace. Bash treats it as a command separator.

With `--configure-env CXXFLAGS=-O2`, consider this single command string containing a literal newline.

```sh
cmake --preset x
echo --fresh
```

The validator constructs one argument list equivalent to `["cmake", "--preset", "x", "echo", "--fresh"]`. It finds a configuration and the required argument.

The remote shell executes two commands. CMake receives no `--fresh`, and the successful `echo` can even mask a failed configuration.

This violates both the fresh-configuration requirement and the claimed refusal of other shell operators.

**Fix:** Reject line breaks and unsupported whitespace before tokenization. Parse only the explicitly supported command grammar, using separators consistent with Bash. Add this multiline example to the local refusal tests, asserting no SSH call, raw log or fake-CMake invocation.

### F93 — The expanded every-header-probe claim exceeds the implementation and tests

**Files** — `tools/imce_os/remote.py:145–151,406–418`, `tests/os/test_remote.py:625–636,673–685`, `research/claims/CLM-OS-REFUSALS.yaml:156–158`, `docs/OS.md:462–466`.

Compiler and tool discovery now runs through the wrapper. That repairs the original implementation defect for those tools.

Three header queries still run directly on the host.

```sh
hostname
date -u +%Y-%m-%dT%H:%M:%SZ
uname -srm
```

The revised claim expressly says **every header probe** runs inside the GPU wrapper. The documentation likewise includes the header probes in the wrapped environment.

A wrapper supplying its own executable search path or execution namespace can produce different host or system information. The runner records the outer values.

The test also establishes the wrapped version of `g++`, but its fake `imce-fake-nvcc` exercises mandatory pin checking. It does not exercise the ordinary `nvcc` header probe at `remote.py:150–151`. Removing that probe or moving it outside the wrapper would escape the existing assertions.

**Fix:** Run all claimed header queries through the wrapper, or explicitly limit the claim and documentation to toolchain probes while identifying host metadata separately. Supply distinguishable inside/outside fixtures for the ordinary `nvcc` probe and the remaining claimed probe categories. Assert the corresponding header values.

### F95 — The sampling tests still permit ignoring individual samples and numeric ordering

**Files** — `tests/os/test_remote.py:673–735`, `tools/imce_os/remote.py:376–395`, `research/claims/CLM-OS-REFUSALS.yaml:158–163`.

The new counter establishes three invocations, and the threshold cases establish both configurable limits and the default boundary. The changing samples establish that the middle sample matters.

However, in every changing sequence, the first and third samples are identical.

Consequently, a selector that performs three queries but intersects only samples one and two passes every current selection case. A selector intersecting only samples two and three also passes.

The following sequence distinguishes the former error.

| Sample | GPU 0 | GPU 1 |
|---|---|---|
| 1 | Idle | Idle |
| 2 | Idle | Idle |
| 3 | Busy | Idle |

The required choice is GPU 1. Ignoring the last sample selects GPU 0. Reversing the sequence exposes a selector ignoring the first sample.

Additionally, every fixture presents GPU rows in ascending index order. Returning the first qualifying row instead of the lowest-numbered GPU passes the existing tests.

**Fix:** Add sequences with GPU 0 busy exclusively in the first sample and exclusively in the last. Add an unsorted table with multiple eligible GPUs, preferably including indices 10 and 2. Assert the selected index, command environment and query count. Include a refusal whose only disqualifying observation occurs in the final sample.

### F99 — Assignment prefixes can override the recorded configuration environment

**Files** — `tools/imce_os/remote.py:307–309,404–405,422–423,442`, `tests/os/test_remote.py:479–494`, `research/claims/CLM-OS-REFUSALS.yaml:143–147`.

The validator expressly removes assignment prefixes before inspecting the executable. Those assignments survive in the command passed to Bash.

Consider the following combination.

```text
--configure-env CXXFLAGS=-O2
```

```sh
CXXFLAGS=-O0 cmake --preset x --fresh
```

The validator accepts the command. The header records `CXXFLAGS=-O2`. The actual CMake process receives `CXXFLAGS=-O0`.

An equally direct example is:

```sh
unset CXXFLAGS && cmake --preset x --fresh
```

The name `unset` is accepted by the current command filter. The configuration receives no supplied compiler flags.

The existing positive test demonstrates propagation through cooperative commands. The claim promises the supplied values reach every command in the accepted grammar.

**Fix:** Refuse command-level assignments and shell builtins capable of replacing or removing the supplied environment within the supported grammar, or launch validated commands individually with the prescribed environment. Add regression cases for overriding, clearing and unsetting a supplied variable. Use the existing fake CMake to establish the actual received values in positive controls.

### F100 — Non-configuration CMake modes satisfy the fresh-configuration requirement

**Files** — `tools/imce_os/remote.py:136–138,316–322`, `tests/os/test_remote.py:496–510`, `research/claims/CLM-OS-REFUSALS.yaml:148–151`.

The validator classifies a `cmake` invocation as a configuration whenever none of its arguments belongs to `_NOT_CONFIGURE`.

That exclusion list omits CMake help and listing modes, including `--help-command`, `--help-module` and `--help-command-list`.

For example:

```sh
cmake --help-command add_executable --fresh
```

The validator counts this as a fresh configuration. It is a request for command documentation. Regardless of how CMake handles the additional argument, the runner has already permitted a command without a configuration to start.

The validator also skips an entire invocation whenever any argument matches a listed non-configuration mode. It does not account for a command that launches another configuration, such as:

```sh
cmake --preset x --fresh && cmake -E env cmake --preset y
```

The second configuration receives no `--fresh`.

**Fix:** Define and recognize the supported configuration forms positively. Refuse ambiguous documentation, listing and command-launching modes when using `--configure-env`, unless their complete argument structure is validated. Add local refusal cases for help modes and a nested configuration through `cmake -E env`.

### F101 — The claim names an eval refusal that the tests never exercise

**Files** — `research/claims/CLM-OS-REFUSALS.yaml:149–151`, `tests/os/test_remote.py:496–526`, `tools/imce_os/remote.py:312–315`.

The revised claim says the tests demonstrate refusal of a command containing `eval`.

The refusal table contains `bash` and `env`, but no `eval` invocation. Removing `eval` from the implementation's forbidden-command set would leave these tests passing.

A discriminating fixture is:

```sh
cmake --preset x --fresh && eval cmake --preset y
```

The first invocation supplies a valid fresh configuration. The second must be refused specifically because it uses `eval`. Without that check, the parser accepts the complete expression.

**Fix:** Add this case with an `eval`-specific diagnostic expectation and the existing assertions for absence of SSH, raw output and fake-CMake execution.

### F102 — Contradictory GPU samples and incomplete identity fields can authorize execution

**Files** — `tools/imce_os/remote.py:381–387,397–402`, `tests/os/test_remote.py:711–737`, `research/claims/CLM-OS-REFUSALS.yaml:159–165`.

The new checks correctly reject nonzero query statuses, empty samples and malformed row syntax. They still accept two classes of invalid query output covered by the revised claim.

**Contradictory samples.** A sample can contain both of these rows.

```text
0, 100, 30000
0, 0, 0
```

Both pass the row expression. `awk` emits index 0 from the second row, discarding the conflicting busy observation. With two more idle observations, GPU 0 is selected.

This is a malformed sample containing contradictory information about one GPU. It does not establish that GPU 0 was idle in all three samples.

**Incomplete identity.** The identity expression accepts a whitespace-only model name and incomplete driver values. For example:

```text
0,  , 550.67
```

```text
0, Fake GPU, 550.
```

The name expression `[^,]+` accepts whitespace, and the driver expression `[0-9][0-9.]*` accepts a trailing dot. `grep -Eqx` also requires only one matching line anywhere in the output, allowing additional contradictory identity rows.

**Fix:** Validate each sample as a mapping from unique GPU indices to unambiguous observations. Require exactly one identity row for the chosen GPU, a nonblank model name and a valid driver version. Add fake-query cases for duplicate conflicting indices, blank names and incomplete driver output, checking status 255 and absence of execution.

### F103 — GPU-wrapper diagnostics can satisfy a tool's version pin

**Files** — `tools/imce_os/remote.py:424–433`, `tests/os/test_remote.py:625–645,739–764`, `research/claims/CLM-OS-REFUSALS.yaml:151–158`, `docs/OS.md:454–457`.

The mandatory version check captures the combined standard output and standard error of the wrapper and the tool.

```sh
v=$(<wrapper> <tool> --version 2>&1 ...)
```

The numerical token check searches the entire combined string.

Consider a GPU wrapper that reports its configured toolkit version on standard error before invoking the requested tool.

```sh
echo "GPU setup requested CUDA 12.9.86" >&2
exec "$@"
```

Suppose the committed device pin is `12.9.86`, while the actual compiler reports:

```text
Cuda compilation tools, release 13.3, V13.3.73
```

The wrapper's diagnostic supplies the required numerical token. The check succeeds and the runner can execute the command with the wrong compiler.

This scenario uses the same diagnostic behavior introduced by the new wrapper-redaction fixture. The test checks the presence of the wrapper pathname, but never combines a version-bearing diagnostic with a mismatched tool.

**Fix:** Separate wrapper diagnostics from the version output being validated. For example, perform the tool invocation and capture within a wrapped shell script, leaving the wrapper's own diagnostics outside the captured tool output. Preserve diagnostic logging and redaction. Add a mismatched-device-version case where the wrapper prints the expected version, asserting status 255 and absence of command execution.

## Acceptance and claims

| Acceptance | Claim | Assessment |
|---|---|---|
| A1 | CLM-OS-VALID | Existing coverage retained. Fresh evidence pending. |
| A2 | CLM-OS-REFUSALS | Return. The revised runner claim remains stronger than the implementation and regression coverage. |
| A3 | CLM-OS-CI | Existing coverage retained. Committed workflow unchanged. |

### A1 — Validation

The uncovered-module regression remains at `tests/os/test_imce_os.py:233`.

The claim-input, context-reference, export and seal-key validation regressions remain at `tests/os/test_plan_data.py:166–283`.

The incremental diff changes none of those validation implementations or tests.

### A2 — OS suite and refusal behavior

The five original acceptance scenarios retain their existing coverage.

| Scenario | Location in `tests/os/test_imce_os.py` |
|---|---:|
| Uncovered module | 233 |
| Self-review | 474 |
| Incompatible overlap | 522 |
| Stale claim after an output change | 537 |
| Oversized brief | 2651 |

The following repairs are substantiated by the committed implementation and tests.

- The option-value grammar rejects empty values, plain words, doubled spaces and shell syntax. The fake CMake captures four independently specified environment values across configuration and build invocations.
- The authoritative pin path is fixed to `cmake/toolchain.json`. The alternate committed file regression establishes that the former environment override cannot change the decision.
- Duplicate JSON object names are detected during decoding, including nested objects and repeated top-level tables.
- The pin-file fixture and expected diagnostic path are independent of `remote.PINS`.
- Mandatory pin failures use execution markers, including missing device tools.
- Failed GPU sampling and identity-query statuses propagate to runner failure. Explicit GPU selection now requires idle observations.
- The sampling regressions establish the default threshold boundary, alternative thresholds, nonzero utilization and the effect of the middle sample.
- The shared log writer redacts the wrapper path before both writing and echoing output. Successful and failing wrapper diagnostics exercise the replacement.

The previous remote-runner coverage outside this repair remains intact. I found no weakened assertion in the unchanged digest, archive-copy, command-status or runner-failure tests.

The remaining discrepancies are detailed in the blocking findings.

### A3 — CI

The committed `.github/workflows/ci.yml` remains unchanged. Its SHA-256 is `f0e4195aec2d9f19cd65acbaaa4f6523bba4403b1b8dfb3213dafde77611db48`.

Lines 8–52 retain the milestone triggers, draft exclusion, full-history checkout, validation, OS suite, overlap checks and stale-claim reporting. The independent workflow expectations remain in `tests/os/test_imce_os.py:2847–2848` and the associated workflow tests.

## Scope and review integrity

I read `AGENTS.md` first, read `docs/OS.md`, generated the requested brief and confirmed the requested subject and HEAD `ef6cde30f6d29d7ae3f3f1bc39e531b5e69d0faf`.

The incremental range `987ca78a2bcc..ef6cde30f6d2` contains two commits.

| Commit | Contribution |
|---|---|
| `f82dbb4` | Previous independent review, evidence record and run-log entry |
| `ef6cde3` | Remote runner, regression tests, revised claim and documentation |

All seven changed paths belong to CTX-OS outputs or its own research records. There are no engine-layer changes, new dependency declarations or alterations to engine invariants. The numerical-domain exceptions do not affect these findings.

The previous report's SHA-256 is `77d72df3bfc63d53fccdc6d365d5529b414bc6b433b985faf01fe96506c1d26e`, matching `research/evidence/EVD-OS-REVIEW-146.yaml:11`. Its subject, reviewed commit, failing verdict and three supported claims agree with the recorded review.

I found no incremental reason to reopen F1–F88. Their ledger dispositions retain the previous scope qualifications.

## Non-blocking observations

- **Device pin failure assertions.** `tests/os/test_remote.py:739–752` checks execution markers for both device pin failures. Contrary to the implementer's description, these two cases do not explicitly assert absence of `== command output`. The marker establishes the claimed execution prevention, so I have closed F97. Adding the corresponding boundary assertions would improve consistency.
- **Sampling interval.** `remote.py:388` retains the one-second delay. The revised claim specifies three samples without promising a tested interval. I have not treated the missing timing assertion as blocking.
- **Pending production pin file.** `cmake/toolchain.json` is absent from the reviewed commit. An untracked version exists in the working tree alongside other CTX-BUILD work. The runner reads committed content, so this working-tree file cannot establish production readiness at the reviewed HEAD.
- **Pending recorded evidence.** The generated brief reports stale claims and the previous returning review. The disclosed cascade has not produced replacement test evidence. I have treated this as the stated pre-evidence review stage.
- **Concurrent working-tree changes.** The working tree contains changes to build configuration outside the reviewed range. I excluded those changes from this incremental judgment.
- **Review execution.** I wrote none of this node. I did not build the project, run CTest, execute the OS suite or initiate a remote run. The reported 38 passing local tests are implementer-provided and were not independently reproduced.

The return is based on the remaining discrepancies in the expanded A2 runner claim and its regression coverage.

VERDICT: return
