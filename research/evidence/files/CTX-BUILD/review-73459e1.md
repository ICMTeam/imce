SUBJECT: d77c19456bae49a09c2f33cc73ca5da32145f38887e1baf64b5f9e9d8d136b6a

Reviewer: codex (codex exec --sandbox read-only, reasoning effort medium; it wrote none of the node). Local paths are shortened to <repo> and <home>.

## Findings ledger

| Finding | State |
|---|---|
| F1. GCC dependencies omit headers analysed by clang-tidy | Fixed. Unchanged. |
| F2. A newly shadowing header can reuse a stale pass | Fixed. Unchanged. |
| F3. Cache identifiers conflate distinct paths | Fixed. Unchanged. |
| F4. The cache fixture does not establish failure exclusion or source invalidation | Fixed. Unchanged. |
| F5. Preset filters remove configuration-dependent layering checks | Fixed. Unchanged. |
| F6. Parallel listing fixtures can interfere with the layering check | Fixed. Separate fixture directories remain in use. |
| F7. Compiler-independent mutation tests remain outside the once suite | Withdrawn. A5 limits this obligation to CTX-BUILD's tests. |
| F8. The second scan can store a pass under obsolete configuration or compile commands | Fixed. Unchanged. |
| F9. A5's exclusive once-suite requirement contradicts the retained CPU presets | Fixed. Unchanged. |
| F10. The FAST claim incorrectly locates every runtime fixture tree beneath the build fixture directory | Fixed. Unchanged. |
| F11. Historical failures remain unresolved under the binding evidence rules | Withdrawn as a content-review blocker. Replacement evidence remains mandatory before gluing. |
| F12. The jobs test rejects a valid one-job configuration | Fixed. Unchanged. |
| F13. Wrong-major refusal can miss the compiler selected by CMake | Fixed under the revised compiler-determination contract. |
| F14. The host compatibility guard does not establish its full claim | Fixed. Unchanged. |
| F15. A6 requires both CUDA presets to build, but the claim covers compilation only for Release | Fixed. Both builds now also have successful recorded runs. |
| F16. The pinned-major control mistakes toolkit discovery for an attempted compilation | Fixed. Discovery remains separately handled. |
| F17. CMake can identify a wrong-major compiler and fail before loading the IMCE check | Fixed under the lead-approved contract. |
| F18. The user-override refusal has an undocumented exception | Fixed. Both override cases remain registered. |
| F19. The refusal fixtures verify only part of the promised diagnostic | Fixed. The literal comparison remains intact. |
| F20. The incomplete-determination fixture accepts identification failure | Fixed for the pinned CMake. Both diagnostic assertions remain intact. |
| F21. The new CMake version guard rejects the recorded CI environment | Fixed. The lead-directed version-specific skip works in the recorded CI run. |
| F22. The revised CUDA claim attributes the configuration fixtures to the wrong CI CMake version | **New, blocking.** |

## Blocking finding

### F22 — The recorded CI run does not establish the claimed CMake 4.5.1 behaviour

- `research/claims/CLM-BUILD-CUDA.yaml:54–58`
- `research/evidence/EVD-BUILD-CI-110.yaml:162–164,212–214`
- `cmake/tests/CMakeLists.txt:504–523`

The revised claim identifies CMake 4.5.1 as the version in the last recorded CI run for the incomplete-determination skip. It also says the other configuration cases run under both versions and that the first CI run of the M1 layer end confirms the described 4.5.1 override behaviour.

I checked the five raw job logs of `EVD-BUILD-CI-110` against their recorded SHA-256 digests and sizes. All five match.

The jobs used different CMake versions.

| Job | Recorded CMake | CUDA configuration fixtures selected |
|---|---|---|
| gcc-debug | 4.5.2 | No |
| gcc-release | 4.5.2 | No |
| clang-debug | 4.5.2 | No |
| clang-release | 4.5.1 | No |
| once | **4.5.2** | Yes |

The relevant raw log is `.imce-evidence/CTX-BUILD/ci-build-53151748799-once.log`, whose SHA-256 is `bde847483db1a9c1fb1a188aa01c1bb67e101ceec517dcc33915e1321401effd`.

| Log line | Recorded result |
|---|---|
| 244 | `cmake version 4.5.2` |
| 1030 | `configure_other_major_undetermined` skipped |
| 1032–1036 | Wrong-major, older-major and pinned-major cases passed |
| 1038–1041 | Flags and both override cases passed |
| 1062 | CTest lists the incomplete-determination case as skipped |

**Failing scenario.** Use the actual recorded workflow run `53151748799` to substantiate the revised claim.

The only job running CMake 4.5.1 is `clang-release`. Its raw log records that version at line 249 and the configuration-dependent `compat_inert` test at lines 1690–1693. Its preset excludes the once-labelled configuration fixtures. Consequently, it exercises neither the skip nor the fake-compiler override cases.

The job that exercises those cases uses 4.5.2. The recorded result therefore cannot confirm their claimed execution under 4.5.1.

The distinction matters because the repair explicitly makes fixture behaviour version-dependent. This is a false statement about the recorded environment under the requested blocking bar.

**Fix.** Correct `CLM-BUILD-CUDA` to identify 4.5.2 as the CMake version of CI-110's `once` job. Distinguish the inspection of 4.5.1's modules from the observed fixture behaviour under 4.5.2. Limit the execution claim to the versions actually exercised, or supply separate evidence for the 4.5.1 configuration fixtures.

Preserve the pinned-host diagnostic assertions and the existing CI test selection. Renew affected evidence against the corrected claim specification as required by `docs/OS.md`.

## Verification of F21

`cmake/cuda/tests/ImceCudaToolchainTest.cmake:95–105` reads the CMake pin independently from `cmake/toolchain.json`. Only `other_major_undetermined` takes the new version-dependent return.

`cmake/tests/CMakeLists.txt:521–523` attaches the skip expression specifically to that test. The recorded CI result confirms that CTest recognises the skip.

Under the pin, `ImceCudaToolchainTest.cmake:192–205` still requires all six conditions.

- Configuration fails.
- The identification marker exists.
- The continuation marker is absent.
- The IMCE major-refusal diagnostic is absent.
- CMake reports successful NVIDIA identification with the expected version.
- CMake reports failure to extract the implicit link line.

The expected diagnostic strings remain independent of the production check. The complete-determination and override cases retain their previous assertions.

I accept the explicitly lead-directed restriction of this diagnostic-sensitive fixture to the pinned host. The original deterministic CI failure is resolved. F22 concerns the resulting claim's account of the execution environment.

## Evidence and successor review

I verified the source digests and available recorded sizes of all ten new CTX-BUILD evidence records, including review 158. They agree with the corresponding files.

| Record | Assessment |
|---|---|
| CI-110 | All five jobs passed. The original failing tidy header fixture passed in the once job. Suitable successor to CI-6 for CHECKS. |
| CUDA-DEBUG-2 | Clean preset tree, toolkit-only mode, NVIDIA 12.9.86 with GNU 14.3.0 host compiler, successful build. |
| CUDA-RELEASE-2 | Same pinned compiler combination and clean tree, with all four named CUDA providers enabled. Successful build. |
| CUDA-DEBUG-1 and CUDA-RELEASE-1 | Raw logs end with exit status zero. Both failed records remain preserved. The replacement commands remove the respective preset trees before configuring. |
| A1-GCC-110 | All 492 selected tests passed. This establishes functional execution of that suite. |
| ONCE-110 and ONCE-WARM-110 | Both correctly recorded as failures. Their logs report no tests found and exit status 8. |
| WERROR-CONTROL-110 | The deliberately failing fixture fails with warnings-as-errors disabled, as intended by the inverted control command. |

The CUDA successor commands strengthen the clean-build condition and preserve the original preset and provider settings. Their toolkit-only classification agrees with the updated operating rules.

The CI record names `fac61dc` as its recording commit and identifies `ee9ac86` as the workflow checkout. The intervening changes are CTX-BUILD evidence and run-log bookkeeping. I found no tested-content discrepancy between those commits.

## Non-blocking observations

- **Timing remains outstanding.** `research/evidence/EVD-BUILD-A1-GCC-110.yaml:54` reports 2035.71 seconds for the test portion alone. Its command does not specify `-j 16`, and it ran on the remote host. This functional pass cannot establish the FAST claim's specified development-machine timing. The replacement timing evidence must establish the claimed environment, parallelism and elapsed time.
- Both failed once rounds still require resolution under the identical-command and configuration rules. I have not credited ongoing or uncommitted reruns.
- The sanitizer baseline adjustment in `52b9b56` was additional CTX-BUILD content beyond the implementer's summary. It changes eight expected lines for the four optimised sanitizer presets. The comparison remains exact, and the recorded CI `presets_resolved` test passed.
- Removing HDF5 installation and version reporting is consistent with the provider-off CI configuration and the stated lead decision. The provider-specific evidence remains the owning node's responsibility.
- The earlier observation about the workflow comment overstating cache recovery after timeout remains non-blocking.
- The default brief exceeded 60,000 characters. Repeating the requested command with `--limit 100000` produced the specified review subject.

## Acceptance and scope

| Item | Assessment |
|---|---|
| A1 — CPU presets | Functional GCC and CI coverage recorded. Successful pinned-host once and remaining replacement rounds are outstanding. |
| A2 — Layer targets and discovery | No incremental regression identified. |
| A3 — CI and policy enforcement | F21 resolved. CI-110 passed all five jobs with the documented expected skip. |
| A4 — Attribution | Unchanged. |
| A5 — Timing, caching and suite selection | Cache and suite-selection coverage retained. Timing evidence remains outstanding. |
| A6 — Pinned CUDA toolchain | Both toolkit builds passed. F22 makes the revised execution claim inaccurate. |

I reviewed the committed range `f8c3348..73459e1aaf69` and its commit messages. CTX-BUILD's changes are confined to its build-policy outputs, shared workflow and research records. Changes attributed to other nodes on this layer-end branch remain subject to their owning nodes' reviews.

I found no additional CTX-BUILD test weakening, layer-rule violation or engine-invariant regression.

This was a static review. I did not build the project or run CTest. The verdict concerns committed content and records at the specified subject. F22 is the sole blocking finding.

VERDICT: return
