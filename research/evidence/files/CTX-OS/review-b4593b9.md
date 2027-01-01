SUBJECT: fed58859a5c25d87b2028dab3d299802e7369c2e342f1e98933526274e651834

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
| F92. Conflicting duplicate pin declarations are silently accepted | Fixed |
| F93. Device header probes execute outside the wrapper | Fixed under the revised toolchain-probe contract |
| F94. Device selection and GPU identification succeed despite failed queries | Fixed for the reported query failures |
| F95. GPU sampling tests do not establish three-sample selection | Fixed |
| F96. Wrapper diagnostics disclose the wrapper path | Fixed for the claimed log fixtures |
| F97. Pin refusal tests omit required execution checks | Fixed for execution prevention |
| F98. Pin-file expectations depend on the implementation constant | Fixed |
| F99. Command assignments override the recorded configuration environment | Withdrawn. The command controls its use of exported values. |
| F100. Non-configuration CMake modes satisfy the fresh-configuration check | Withdrawn. CMake invocation classification was removed. |
| F101. Claimed eval refusal lacks a regression case | Withdrawn. The claim no longer promises eval refusal. |
| F102. Contradictory GPU samples and incomplete identity fields are accepted | Fixed for the reported inputs |
| F103. Wrapper diagnostics can satisfy a device tool's version pin | Fixed under the directed trust boundary |
| F104. GPU query transport can bypass output validation | Fixed for all three reported transport cases |
| F105. Device tests do not establish that host pins are checked inside the wrapper | Fixed |
| F106. The no-output pin regression emits a newline | Fixed |
| F107. Duplicate-pin regressions no longer establish all claimed levels independently | Fixed |
| F108. The runner still inspects command text for header probes | Fixed |
| **F109. Pin capture silently removes embedded NUL bytes** | **Fixed, including both previously outstanding NUL-padding cases** |
| F110. Fixed-probe regressions establish absence from the header only | Fixed |
| F111. The committed repository fails its dependency compatibility assertion | Open, explicitly non-blocking under the verified phase-one exception |
| **F112. GPU byte-refusal tests do not establish the claimed diagnostics and identity cases** | **New, blocking** |

## Blocking finding

### F112 — GPU byte-refusal coverage falls short of the revised claim

**Files** — `research/claims/CLM-OS-REFUSALS.yaml:198–202`, `tests/os/test_remote.py:847–861`, `tools/imce_os/remote.py:303–312,345,380`.

The revised claim expressly says that both `select_gpu` and `gpu_identity` take query output as bytes of the closed set, with NUL, CR and non-ASCII bytes refused by value and offset.

The production implementation currently does this correctly through `_text`. The tests do not establish the full claimed behavior.

| Case | `select_gpu` | `gpu_identity` |
|---|---|---|
| NUL | Checks byte value, omits offset | No case |
| CR | Checks byte value, omits offset | No case |
| Non-ASCII `0xff` | Checks byte value, omits offset | Checks exception only |
| Trailing blank row | Checks malformed-row diagnostic | Checks exception |

The new sample assertions at lines 851–856 stop at the byte value. The identity assertions at lines 859–861 remain unchanged from the previous round.

**Failing scenario.** Consider the following otherwise valid identity query outputs.

```python
b"0, Fake\x00 GPU, 550.67\n"
b"0, Fake\r GPU, 550.67\n"
```

Both contain a prohibited byte at offset 7.

A regression that changes `gpu_identity` to decode its input directly as ASCII, bypassing `_text`, would accept both inputs. The identity expression at `remote.py:300` permits either byte inside the name.

The existing non-ASCII identity fixture would still reject an invalid ASCII byte if the replacement decoder translated decoding failure into `StateError`. The existing blank-row and malformed-identity tests would also continue to pass.

Separately, a regression that omits offsets from GPU-specific diagnostics while retaining the byte values would pass every GPU byte assertion. The `PinVerdict` tests establish the offsets for pin output, but cannot detect a change confined to the GPU query paths.

This is a check weaker than the stated claim. It requires no adversarial wrapper, unusual platform or out-of-domain numerical input.

**Fix.** Extend `GpuSelection.test_bytes` with independently specified expected byte values and offsets for both functions.

For the existing sample cases, assert the following diagnostic fragments.

```text
GPU sample 2: byte 0xff at offset 6
GPU sample 2: byte 0x0d at offset 7
GPU sample 2: byte 0x00 at offset 7
```

For identity queries, use valid surrounding fields and place each invalid byte inside the GPU name.

```python
for output, expected in (
    (b"0, Fake\x00 GPU, 550.67\n", "byte 0x00 at offset 7"),
    (b"0, Fake\r GPU, 550.67\n", "byte 0x0d at offset 7"),
    (b"0, Fake\xff GPU, 550.67\n", "byte 0xff at offset 7"),
):
    with self.subTest(output=output):
        with self.assertRaises(StateError) as caught:
            remote.gpu_identity(output, 0)
        self.assertIn(
            f"the identity query of GPU 0: {expected}",
            str(caught.exception),
        )
```

Retain the existing valid identity, trailing blank row and `--help` cases.

The production byte validator needs no change for these examples.

## Verification of previous findings

### F109 — Fixed

The implementation follows the lead-directed separation of capture and comparison.

- `tools/imce_os/remote.py:162–169` redirects probe standard output directly into a file and separately records the probe status or `missing`.
- `remote.py:303–312` checks every byte against the allowed set before decoding.
- `remote.py:315–329` rejects missing or malformed status, nonzero status, empty output, prohibited bytes and absence of an exact LF-separated line.
- `remote.py:403–415` reads the files as bytes and decodes the hex-encoded pinned line.
- `remote.py:539–554` invokes the capture helper through the wrapper for device runs and propagates a failed Python verdict through the runner-failure path.
- `tools/imce_os/cli.py:319–324,434–440` dispatches the new action.

Neither Bash command substitution nor GNU grep processes the captured probe output before the decision.

All three independently specified regression inputs are present.

| Probe output | Expected result |
|---|---|
| `b"15.2.\x000\n"` | Refuse NUL at offset 5 |
| `b"15.2.0\x00\n"` | Refuse NUL at offset 6 |
| `b"15.2.0\x00other\n"` | Refuse NUL at offset 6 |

`tests/os/test_remote.py:579–596` verifies each fake executable's actual bytes before invoking the runner. Each case then checks status 255, the diagnostic, absence of the command-output marker and absence of the execution sentinel.

`tests/os/test_remote.py:742–771` supplies independent expectations for the pure comparison, including the three NUL cases, CRLF, ESC, DEL, UTF-8, malformed status, empty output, valid tab-containing output and an exact final line without LF.

The long-multiline positive control remains at lines 597–602. Failure and missing-tool diagnostics are now distinguished at lines 619–635.

The original counterexamples can no longer produce a successful verdict under the stated trust boundary. F109 is closed.

### F110 — Fixed

The fixed-probe sentinel tests remain unchanged. The production header probe list at `remote.py:460,527–530` remains independent of command text.

### F111 — Confirmed phase-one exception

I ran `tools/imce-os claim stale`. It reported **18 stale claims out of 137**, distributed across exactly the six disclosed contexts.

| Context | Stale claims | Lifecycle |
|---|---:|---|
| CTX-ARCH-TESTS | 3 | glued |
| CTX-BUILD | 5 | glued |
| CTX-DEPS | 2 | glued |
| CTX-EXEC-MODEL | 3 | glued |
| CTX-OS | 3 | glued |
| CTX-F-PACKAGE | 2 | glued |
| **Total** | **18** | |

The dependency changes introduce additional reasons for the existing CTX-DEPS staleness. In particular, the earlier evidence does not test the newly declared `cmake/cuda` and `cmake/toolchain.json` inputs by name.

No additional stale context appeared.

`tests/os/test_decisions_2026_12_27.py:372–399` retains the accepting-review requirement, empty stale-claim assertion and mandatory examination of CTX-DEPS.

I have excluded F111 from the blocking decision under the explicit phase-one direction. The final review after reopening and re-verification must require this compatibility test to pass.

## Acceptance and claims

| Acceptance | Claim | Assessment |
|---|---|---|
| A1 | CLM-OS-VALID | Existing coverage retained. Fresh evidence pending. |
| A2 | CLM-OS-REFUSALS | F109 fixed. Return for F112. F111 deferred. |
| A3 | CLM-OS-CI | Existing coverage retained. Fresh evidence pending. |

### A1 — Validation

The uncovered-module refusal remains at `tests/os/test_imce_os.py:233–237`.

The claim-input, context-reference, declared and default export, and seal-key validation cases remain in `tests/os/test_plan_data.py:166–283`.

The incremental CTX-OS changes affect neither their production validation logic nor their assertions.

### A2 — OS suite

The original five acceptance scenarios retain their existing coverage.

| Scenario | Location in `tests/os/test_imce_os.py` |
|---|---:|
| Invalid state through an uncovered module | 233 |
| Self-review | 474 |
| Incompatible overlap | 522 |
| Stale claim after an output change | 537 |
| Oversized brief | 2651 |

The revised pin tests use hand-written bytes, literal expected versions, independently specified diagnostic fragments, execution sentinels and the independent runner-failure expectation.

I found no weakened existing refusal or successful-execution assertion in the incremental CTX-OS diff. The changed empty-output and missing-tool diagnostics are more specific and retain their execution-prevention checks.

F112 concerns the additional behavior newly claimed for GPU query diagnostics.

### A3 — CI

`.github/workflows/ci.yml:8–52` retains the milestone triggers, draft exclusion, full-history checkout, validation, OS suite, overlap checks and stale-claim reporting.

The independent workflow configuration assertions remain at `tests/os/test_imce_os.py:2836–2862`.

## Scope and record integrity

I read `AGENTS.md` first, read `docs/OS.md`, generated the requested brief and confirmed its review subject against the supplied digest.

The checked-out HEAD was `b4593b964e837ab6ed1ac7232747d214e126ffd3`.

The incremental range contains four commits.

| Commit | Contribution |
|---|---|
| `1b0eb23` | CTX-DEPS CUDA 12.9 verification configuration and claim changes |
| `dcc8891` | CTX-OS review 150, evidence and run-log event |
| `b9f8973` | CTX-OS Python pin verdict, capture helper, documentation and tests |
| `b4593b9` | CTX-BUILD and CTX-DEPS CUDA compatibility flags and associated tests and claims |

The two CTX-OS commits change only the node's outputs and its own research records.

The full requested range also contains seven paths belonging to CTX-BUILD and CTX-DEPS. Those changes are separately attributed in the commit history and fall within the disclosed M1 layer-end work. Their re-verification remains pending under the phase-one direction. This review does not certify their CUDA claims or establish their readiness for glue.

The prior report's computed SHA-256 is `5d4bf7182fb0ec13b9ddf747737a2b8bb42c221af1f4a0435582917368c24c11`, matching `research/evidence/EVD-OS-REVIEW-150.yaml:11`.

The prior report names checkout `2cc3cbd`, while its evidence record and run-log event name `1b0eb23`. The intervening commit changes only CTX-DEPS files outside the prior CTX-OS review subject and recorded tested paths. The review subject, returning verdict and three supported claims agree. I found no material change to the reviewed CTX-OS content across those commits.

The committed diff passes `git diff --check`. The working tree was clean at inspection. The CTX-OS change introduces no third-party dependency or engine-layer change. I found no violation of the engine invariants.

## Non-blocking observations

- **Probe-directory cleanup.** `tools/imce_os/remote.py:464–465,498–516,549–556` removes the per-run probe directory after successful checks. A failed query or pin check calls `fail`, which exits before cleanup. Consequently, the implementer's description of unconditional removal is broader than the implementation. An exit trap would cover refusal paths. Neither the revised claim nor the acceptance items promise unconditional cleanup, so this is non-blocking.
- **Trust boundary.** The stated assumptions about the host and wrapper remain applicable. No blocking finding relies on forged output or forged exit status.
- **Evidence freshness.** All three CTX-OS claims remain stale as disclosed. The phase-one exception does not establish fresh acceptance evidence.
- **Execution limits.** The reported 50 passing local remote-runner tests are implementer-provided. I did not independently execute them.

I wrote none of this node. I did not build the project, run CTest, execute the OS suite or initiate a remote run.

F109 is closed. F111 remains deferred under the verified exception. F112 is the sole blocking finding because the revised claim promises GPU byte diagnostics that the committed regressions do not fully establish.

VERDICT: return
