SUBJECT: 252e7bcf34af2d8f7affef09a9a171b8b85f41016755364a46dd810d8c913a90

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
| **F89. Fresh configuration check accepts shell comments and unrelated arguments** | **Open** |
| **F90. Configure-environment coverage and flags-only validation fall short of the claim** | **Open** |
| **F91. Alternate pin file bypasses the repository toolchain** | **Open** |
| **F92. Conflicting duplicate pin declarations are silently accepted** | **Open** |
| **F93. Device header probes execute outside the wrapper** | **Open** |
| **F94. Device selection and GPU identification can succeed despite failed queries** | **Open** |
| **F95. GPU sampling tests do not establish three-sample selection or the configurable threshold** | **Open** |
| **F96. Wrapper diagnostics disclose the wrapper path** | **Open** |
| **F97. Pin refusal tests omit required execution checks** | **Open** |
| **F98. Pin-file expectations depend on the implementation constant** | **Open** |

## Blocking findings

### F89 — Fresh configuration check accepts shell comments and unrelated arguments

**Files:** `tools/imce_os/remote.py:245–263`, `tests/os/test_remote.py:469–474`, `research/claims/CLM-OS-REFUSALS.yaml:143–145`.

The runner checks whether `shlex.split(command)` contains the string `--fresh`. This does not establish that CMake receives that option.

The committed positive test demonstrates the defect directly.

```sh
echo "flags $CXXFLAGS|$CFLAGS" # --fresh
```

The shell discards the comment. The test invokes no configuration command.

A consequential example is:

```sh
cmake --preset x # --fresh
```

With an existing cache, this passes the runner's check without requesting a fresh configuration. Another example is `cmake --preset x && echo --fresh`.

The resulting log can advertise compiler flags that the configuration never consumed.

**Fix:** Require a supported CMake configuration invocation with `--fresh` as an actual argument to that invocation. Reject unsupported command structures when this cannot be established. Convert malformed shell input into `StateError`. Replace the positive fixture with a fake CMake executable that independently captures its arguments and environment. Add refusal cases for comments and unrelated commands.

### F90 — Configure-environment coverage and flags-only validation fall short of the claim

**Files:** `tools/imce_os/remote.py:121–126,249–259`, `tests/os/test_remote.py:469–489`, `research/claims/CLM-OS-REFUSALS.yaml:143–145`.

The value expression accepts arbitrary sequences of permitted characters, including empty values and plain words.

For example, all of these pass the assignment check:

```text
CXXFLAGS=
CFLAGS=ordinary text
LDFLAGS=somefile.o
```

The claim says the values are flags-only. The implementation establishes a character restriction.

The positive test also supplies only `CXXFLAGS`. Its assertion that `CFLAGS` expands to an empty string does not establish that a supplied `CFLAGS` value is exported. There is no positive exercise of `CUDAFLAGS`, `LDFLAGS`, or simultaneous distinct assignments.

An implementation exporting only `CXXFLAGS` would pass the new tests.

**Fix:** Define the supported flag syntax precisely and enforce it, or qualify the claim to describe the actual character restriction. Exercise all four permitted names together with independent nonempty values, checking both the command environment and every header entry. Include negative examples appropriate to the resulting contract.

### F91 — Alternate pin file bypasses the repository toolchain

**Files:** `tools/imce_os/remote.py:59–60,116–120,183–186,402`, `docs/OS.md:454–457`, `research/claims/CLM-OS-REFUSALS.yaml:146–149`.

The binding description requires the tools pinned in `cmake/toolchain.json` at the commit being run.

`IMCE_REMOTE_PINS` permits the caller to select any normal repository path instead.

Consider a commit containing both files below.

| File | Host pins |
|---|---|
| `cmake/toolchain.json` | `cc` version `15.2.0` |
| `fixtures/alternate.json` | `cc` version `14.1.0` |

On a host reporting `14.1.0`, setting `IMCE_REMOTE_PINS=fixtures/alternate.json` allows execution. The required pin is never inspected.

This also allows an alternate file containing fewer tools to omit mandatory checks.

**Fix:** Always load the authoritative committed pin file for recorded runs. Remove the production override or require any alternate source to agree with every mandatory pin. Add a regression using conflicting committed files and a command execution marker.

### F92 — Conflicting duplicate pin declarations are silently accepted

**Files:** `tools/imce_os/remote.py:227–242`, `tests/os/test_remote.py:520–533`, `research/claims/CLM-OS-REFUSALS.yaml:146–150`.

The JSON decoder uses its default duplicate-name behavior. It retains the final occurrence.

For example:

```json
{
  "host": {
    "imce-fake-cc": "14.1.0",
    "imce-fake-cc": "15.2.0"
  }
}
```

The fixture's compiler reports `15.2.0`. This file therefore permits execution despite conflicting declarations for the same tool. Reversing the entries changes the decision. Repeated `host` or `device` keys can discard entire tables.

The malformed-file tests cover invalid JSON, missing tables, empty tables and invalid names or versions. They do not cover ambiguous duplicate declarations.

**Fix:** Decode with duplicate-key detection at every object level and convert duplicates into `StateError`. Test conflicting duplicates in both orders, including duplicate top-level tables, with no SSH call and no log creation.

### F93 — Device header probes execute outside the wrapper

**Files:** `tools/imce_os/remote.py:279–280,343–352,359–368`, `tests/os/test_remote.py:545–571`, `research/claims/CLM-OS-REFUSALS.yaml:150–152`.

The mandatory pin checks use the GPU wrapper during a device run. The ordinary header probes still execute directly on the host.

This includes `c++`, `g++`, `clang++`, `cmake`, `ctest`, `ninja`, `doxygen`, `python3`, compiler names extracted from the command, and the first `nvcc` probe.

Consider a host where the wrapper exposes another compiler or CUDA installation. The header may report the unwrapped compiler version, followed by a successful wrapped pin check for a different version. The evidence then contains contradictory toolchain information.

The positive test checks only that `imce-fake-nvcc --version` appears in the wrapper log. It does not detect unwrapped probes.

**Fix:** Perform device-run tool discovery and version reporting in the same wrapped environment as the command. Use fixtures with distinguishable wrapped and unwrapped versions. Assert that the header reports the wrapped versions and that all relevant probes went through the wrapper.

### F94 — Device selection and GPU identification can succeed despite failed queries

**Files:** `tools/imce_os/remote.py:314–334,348–353`, `tests/os/test_remote.py:556–584`, `docs/OS.md:462–466,583`.

There are two unchecked failure paths.

1. The sampling pipeline ends in `sort -n` without `pipefail`. A failing `nvidia-smi` that produces a partial idle-looking row can still contribute a successful sample.
2. The GPU identity query runs inside an `echo` substitution. Its exit status is discarded.

For a concrete example, set `IMCE_REMOTE_GPU=9` on a host with only indices 0 and 1. The explicit-index branch skips sampling. A failing `nvidia-smi -i 9` merely inserts its diagnostic into the header. If the wrapped pin checks succeed, a command such as `echo OK` can still produce a successful result.

The runner has then failed to establish that the named GPU exists or to record its model and driver.

The same identity-query defect applies when a GPU selected automatically becomes unavailable.

**Fix:** Check the status of each sampling invocation independently, validate its parsed rows, and require a successful identity query returning the selected GPU and its driver before running the command. Add failure fixtures for partial sample output with a nonzero exit, an unavailable explicit index, and a failed identity query after automatic selection. Each should establish exit 255 and absence of command execution.

### F95 — GPU sampling tests do not establish three-sample selection or the configurable threshold

**Files:** `tests/os/test_remote.py:550–584`, `research/claims/CLM-OS-REFUSALS.yaml:151–154`.

The fake `nvidia-smi` returns the same table for every utilization query.

Both the successful and unsuccessful automatic-selection cases would pass if the runner sampled only once. They would also pass if the runner used only the final sample.

Neither case changes `IMCE_REMOTE_GPU_FREE_MIB`. The default-boundary condition is not exercised either.

The busy GPU in the successful fixture has both high utilization and high memory consumption. A selector that ignored utilization altogether could pass every existing selection test.

**Fix:** Make the fake device query return a sequence of independently specified samples. Include at least the following cases.

- A lower-index GPU idle in the first and third samples but busy in the second.
- A GPU with nonzero utilization and low memory consumption.
- A GPU exactly at the configured memory limit and one immediately above it.
- A nondefault threshold that changes which GPU is eligible.
- No GPU idle across all three samples, even though each sample contains an idle GPU.

Assert the sample count, selected index, command environment and refusal execution marker. Check the sample interval through a controlled clock or sleep fixture if that timing remains part of the promised behavior.

### F96 — Wrapper diagnostics disclose the wrapper path

**Files:** `tools/imce_os/remote.py:86–89,348–352,413–416,469–470`, `tests/os/test_remote.py:571`, `research/claims/CLM-OS-REFUSALS.yaml:150–151`.

The log writer replaces only the remote root. It does not redact the wrapper path.

A wrapper outside the remote root can print its own pathname in a diagnostic, for example:

```sh
echo "$0: GPU setup warning" >&2
exec "$@"
```

The wrapped command's diagnostic reaches the local log unchanged. A failed device identity query can also include the wrapper pathname in the header.

The current successful fixture never emits the pathname, so its absence assertion cannot detect this defect.

**Fix:** Redact the configured wrapper pathname from all logged and echoed runner output, including failure diagnostics. Add a fixture whose wrapper emits its pathname on a successful invocation and a failing invocation. Check both resulting logs independently.

### F97 — Pin refusal tests omit required execution checks

**Files:** `tests/os/test_remote.py:514–518,520–533,586–590`, `research/claims/CLM-OS-REFUSALS.yaml:147–150`.

The wrong-host-version cases correctly use a `touch` marker. The missing-host-tool and wrong-device-version cases instead run `true` and assert only status and diagnostic text.

A regression that executed the command before reporting either failure could pass those tests.

The malformed-pin-file cases check the SSH log but do not establish that the raw log remains absent. They also cover only host-table validation. A malformed device table on a device run has no corresponding refusal case.

**Fix:** Use execution markers for missing tools and device-pin mismatches, including a missing device tool. Assert that the command boundary is absent from the log. Add malformed device-table cases and check both the absence of SSH calls and the absence of a log for every local pin-file refusal.

### F98 — Pin-file expectations depend on the implementation constant

**Files:** `tests/os/test_remote.py:66,524,532,536`, `tools/imce_os/remote.py:120`.

The fixture writes its authoritative pin file using `remote.PINS`, then uses the same implementation constant to modify that file and check the refusal diagnostic.

Changing the implementation's default from `cmake/toolchain.json` to another path moves the fixture and its expectations with it. The tests can continue to pass while the runner violates the specified repository path.

This conflicts with the independent-reference rule in `docs/OS.md`.

**Fix:** Define the expected path independently in the test from the documented requirement. Create and modify that literal repository path. Include a conflicting alternate file to establish that the canonical committed file governs the decision.

## Acceptance and claims

| Acceptance | Claim | Assessment |
|---|---|---|
| A1 | CLM-OS-VALID | Existing acceptance coverage retained. Fresh evidence pending. |
| A2 | CLM-OS-REFUSALS | Return. The expanded runner claim has implementation and coverage defects. |
| A3 | CLM-OS-CI | Existing acceptance coverage retained. Workflow unchanged. |

### A1 — Validation

The uncovered-module regression remains at `tests/os/test_imce_os.py:233`.

The claim-input, context-reference, export and seal-key refusal tests remain at `tests/os/test_plan_data.py:166–283`.

The incremental implementation changes do not modify those validation paths or their tests.

### A2 — OS suite and refusal behavior

The five original acceptance scenarios retain their existing coverage.

| Scenario | Location in `tests/os/test_imce_os.py` |
|---|---:|
| Uncovered module | 233 |
| Self-review | 474 |
| Incompatible overlap | 522 |
| Stale claim after an output change | 537 |
| Oversized brief | 2651 |

The previous remote-runner assertions are retained. The fixture changes preserve the configured PATH and parallelism checks, digest-mismatch execution markers, archive-copy behavior, runner-failure protocol and command-status framing.

The new version-token tests independently exercise mismatched versions, a longer leading number and an additional dotted component. The matching condition at `remote.py:361` implements the documented numerical boundary.

The expanded claim at `CLM-OS-REFUSALS.yaml:142–156` nevertheless exceeds what the implementation and tests establish, as detailed in F89–F98.

### A3 — CI

The workflow remains unchanged. Its SHA-256 is `f0e4195aec2d9f19cd65acbaaa4f6523bba4403b1b8dfb3213dafde77611db48`.

`.github/workflows/ci.yml:8–52` retains the milestone triggers, draft exclusion, full-history checkout, validation, OS suite, overlap checks and stale-claim reporting.

The previous independent workflow expectations remain in place.

## Scope and review integrity

I read `AGENTS.md` first, read `docs/OS.md`, generated the requested brief and confirmed the subject and HEAD `987ca78a2bcce30640bc3078ae66c1ec35e1be0c`.

I inspected the committed incremental range `672988a38f07..987ca78a2bcc`, its history, the CTX-OS implementation and test changes, and the relevant records.

The intervening history includes the previous CTX-OS and CTX-SCOPE-2 repair and subsequent foundation and kernel integrations. The current layer-end work comprises three commits after `4ce25a7`.

| Commit | CTX-OS contribution |
|---|---|
| `3628293` | Reservation and lead-decision records |
| `af6f753` | Remote runner, CLI, tests and documentation |
| `987ca78` | Expanded refusal claim |

These three commits change only CTX-OS outputs and its own research records. They introduce no engine-layer changes or dependency declarations. The numerical-domain exceptions are immaterial.

The SHA-256 of `research/evidence/files/CTX-OS/review-672988a.md` is `8c0431d27cd884da733461f81f5c1873031b6494b28382c6c7471204d244ddaf`, matching EVD-OS-REVIEW-145.

I found no incremental regression requiring reopening F1–F88. Their dispositions above retain the previous scope qualifications.

## Non-blocking observations

- **Pending CTX-BUILD output.** `cmake/toolchain.json` is absent at the reviewed HEAD. This agrees with the disclosed sequencing of the layer-end work. The runner's default production path cannot yet complete a run at this commit. The forthcoming owning-node change and integrated evidence remain necessary.
- **Pending evidence.** The current claim still cites EVD-OS-TESTS-144 and EVD-OS-REVIEW-145, which predate the expanded specification and implementation. No replacement round is present. I have treated this as the disclosed pre-evidence stage of the cascade.
- **Repository compatibility.** The reported local failure is consistent with `tests/os/test_decisions_2026_12_27.py:372–399`, which checks live glued-node review and claim freshness. Preserve that assertion and obtain a passing integrated round after re-verification.
- **Device override semantics.** `docs/OS.md:463–464` promises refusal to share a busy GPU, while the implementation treats an explicit index as an override of idle sampling. The claim expressly provides the named-GPU alternative. Clarify whether the explicit override also waives the idle requirement.
- **Test execution.** I wrote none of this node. I did not build the project, run CTest, execute the OS suite or initiate a remote run. The reported local result of 443/444 is implementer-provided and was not independently reproduced.

The return is based on the expanded runner claim and its regression coverage. The prior findings remain resolved.

VERDICT: return
