SUBJECT: a933042eb39ff34adf1a6537bd4c123a82ba7f6944d634b2ceafef37d4a8357e

Reviewer: codex (codex exec --sandbox read-only, reasoning effort medium; it wrote none of the node). Local paths are shortened to <repo> and <home>.

## Findings ledger

| Finding | State |
|---|---|
| F1. GCC dependencies omit headers analysed by clang-tidy | Fixed. Unchanged. |
| F2. A newly shadowing header can reuse a stale pass | Fixed. Unchanged. |
| F3. Cache identifiers conflate distinct paths | Fixed. Unchanged. |
| F4. The cache fixture does not establish failure exclusion or source invalidation | Fixed. Unchanged. |
| F5. Preset filters remove configuration-dependent layering checks | Fixed. Unchanged. |
| F6. Parallel listing fixtures can interfere with the layering check | Fixed. Unchanged. |
| F7. Compiler-independent mutation tests remain outside the once suite | Withdrawn. A5 expressly limits the labelling obligation to CTX-BUILD's tests. |
| F8. The second scan can store a pass under obsolete configuration or compile commands | Fixed. Unchanged. |
| F9. A5's exclusive once-suite requirement contradicts the retained CPU presets | Fixed. The explicit exceptions remain. |
| F10. The FAST claim incorrectly locates every runtime fixture tree beneath the build fixture directory | Fixed. The exceptions remain documented. |
| F11. Historical failures remain unresolved under the binding evidence rules | Withdrawn as a content-review blocker. Replacement evidence remains mandatory before gluing. |
| F12. The jobs test rejects a valid one-job configuration | Fixed. Unchanged. |
| F13. Wrong-major refusal can miss the compiler selected by CMake | Fixed under the revised compiler-determination contract. |
| F14. The host compatibility guard does not establish its full claim | Fixed. Unchanged. |
| F15. A6 requires both CUDA presets to build, but the claim covers compilation only for Release | Fixed. Both builds remain covered. |
| F16. The pinned-major control mistakes toolkit discovery for an attempted compilation | Fixed. Unchanged. |
| F17. CMake can identify a wrong-major compiler and fail before loading the IMCE check | Fixed under the lead-approved contract. |
| F18. The user-override refusal has an undocumented exception | Fixed. Both override cases remain registered. |
| F19. The refusal fixtures verify only part of the promised diagnostic | Fixed. The literal comparison remains intact. |
| F20. The incomplete-determination fixture accepts identification failure | Fixed for the pinned CMake. Both diagnostic assertions remain intact. |
| F21. The new CMake version guard rejects the recorded CI environment | Fixed. The version-specific skip remains effective. |
| F22. The revised CUDA claim attributes the configuration fixtures to the wrong CI CMake version | **Fixed.** The claim identifies the correct job and version and removes the unsupported module-reading account. |
| F23. The planned CPU matrix commands do not record the elapsed time promised by A5 and FAST | **New, blocking.** |

## Blocking finding

### F23 — The planned matrix evidence cannot establish the revised timing claim

- `research/contexts/CTX-BUILD.yaml:36–42`
- `research/claims/CLM-BUILD-FAST.yaml:5–12`
- `tools/imce_os/remote.py:553–556,591–605,704–710`
- `research/evidence/EVD-BUILD-A1-GCC-111.yaml:7–9,54`

A5 requires the recorded rounds to give the time of each CPU configuration, including its build and per-configuration tests. FAST specifies the elapsed time of configuring, building and testing each of the four compiler-named CPU presets.

The proposed matrix command contains no elapsed-time measurement covering those operations.

The remote runner does not supply one automatically. It prints a UTC date before the toolchain probes and input checks, executes the requested command, checks the inputs again and reports the exit status. It records no finishing timestamp or elapsed duration for the command.

CTest's `Total Test time (real)` measures the test phase. CMake's configuration and generation timings do not account for the intervening Ninja compilation.

**Failing scenario.** Execute the proposed four matrix commands successfully, exactly as supplied in the review request, and record their ordinary remote logs.

Each record can establish successful configuration, compilation and testing with the requested parallelism. None necessarily supplies the elapsed duration of that complete sequence.

The new GCC-111 record demonstrates the problem in the actual recording environment. Its log contains configuration timings, Ninja progress, successful execution of 492 tests and a CTest duration of 2225.18 seconds. It supplies no duration for the complete configure/build/test sequence. Adding `--parallel 32` and `-j 16` does not introduce that measurement.

Subtracting the log header's date from the evidence record's `recorded_at` would include probes, digest checks and the delay before recording, potentially across different clocks. That would measure a different interval.

**Fix.** Retain the revised A5 and FAST wording and instrument the four matrix commands before running them. For example, use the remote runner's Bash command environment to time the complete sequence after removing the old tree.

```bash
rm -rf build/gcc-debug &&
TIMEFORMAT='IMCE CPU total elapsed: %3R seconds' &&
time {
  cmake --preset gcc-debug --fresh -DIMCE_DEPENDENCY_OFFLINE=ON &&
  cmake --build --preset gcc-debug --parallel 32 &&
  ctest --preset gcc-debug -j 16
}
```

Use the equivalent command for each remaining matrix preset. Record the actual command, preserve its exit status and retain the elapsed-time line in the evidence.

The two once commands can retain their proposed exact texts. CTest already measures the interval FAST names for those runs. Compare their reported real times on the same built tree and verify that the second run actually has reusable clang-tidy passes.

This finding concerns the strength of the planned measurement. It does not challenge the lead's decision to remove the development-machine deadline. **No further claim-specification change is necessary to fix F23.**

## Verification of F22

I checked the five raw CI-110 job logs against their recorded SHA-256 digests and sizes. All five agree.

| Job | Recorded CMake | Configuration fixtures selected |
|---|---|---|
| gcc-debug | 4.5.2 | No |
| gcc-release | 4.5.2 | No |
| clang-debug | 4.5.2 | No |
| clang-release | 4.5.1 | No |
| once | 4.5.2 | Yes |

The relevant log is `.imce-evidence/CTX-BUILD/ci-build-53151748799-once.log`.

| Log lines | Result |
|---|---|
| 244 | CMake 4.5.2 |
| 1030 | `configure_other_major_undetermined` skipped |
| 1032–1036 | Wrong-major, older-major and pinned-major cases passed |
| 1038–1041 | Flags and both override cases passed |
| 1062 | CTest's skipped-test summary |

The revised account in `CLM-BUILD-CUDA.yaml:51–59` agrees with those observations.

The raw CI log reports the skip without reproducing the complete reason string. The reason is independently established by the version check in `cmake/cuda/tests/ImceCudaToolchainTest.cmake:95–105` and the specific skip expression in `cmake/tests/CMakeLists.txt:521–523`.

The pinned-host assertions at `ImceCudaToolchainTest.cmake:192–205` remain unchanged. The passing and refusal cases retain their independent expectations.

The revised claim no longer attributes execution of these cases to 4.5.1 or relies on an unrecorded inspection of that version's modules. F22 is resolved.

## Claim and acceptance wording review

| Item | Assessment against the planned round |
|---|---|
| A1 / PRESETS | The four matrix runs and successful once rerun would support the stated preset coverage. The offline dependency setting and explicit parallelism do not remove the required checks. |
| A2 / LAYERS | No wording defect identified. Preserve the existing graph, mutation, discovery and incremental-build checks, including the minimum-CMake successor. |
| A3 / CHECKS | No wording defect identified. CI-110 supports the unchanged CHECKS specification. The WERROR control must demonstrate the intended fixture failure with warnings-as-errors disabled. |
| A4 / NOTICE | No wording defect identified. The once suite retains the vendored-content and attribution checks. |
| A5 / FAST | F23 applies. The warm-cache comparison is supportable if the two actual results establish it. The revised mechanism, suite-selection and cache statements otherwise remain consistent with the previously reviewed tests. |
| A6 / CUDA | F22 fixed. The proposed toolkit builds and pinned-host fixture runs would support the revised claim, subject to successful execution and fresh records. |

I found no other blocking claim or acceptance wording defect.

### Additional wording observations

- **A5's timing scope.** `CTX-BUILD.yaml:36–39` could distinguish the four compiler-named CPU configurations more explicitly from the legacy `cpu-debug` and `cpu-release` presets. FAST already names the four configurations and associates the two cache states with `once`. I read A5 consistently with that specification. This is non-blocking.
- **FAST's parallelism.** `CLM-BUILD-FAST.yaml:45` still says the recorded runs pass under `ctest -j 16`. The proposed matrix commands establish that for the per-configuration suites. The exact once commands do not specify a job count. The remote runner can supply `CTEST_PARALLEL_LEVEL` through `IMCE_REMOTE_JOBS` at `tools/imce_os/remote.py:505–508`. Preserve evidence of the effective setting if the statement is intended to include the once rounds. The revised opening sentence expressly attaches `-j 16` to the four matrix presets, so I do not treat this as a second blocker.
- **Warm-cache comparison.** The statement is deliberately confined to the cited records. A successful warm run that takes longer than the emptied run would leave that sentence unsupported. Both observed times must be reported honestly. A successful exit alone cannot establish the comparison.
- **CUDA compiler determination.** A6's short description continues to rely on the detailed determination boundary in the CUDA claim. That boundary was previously approved and remains clear in the claim.
- **CUDA skip wording.** The version-specific behaviour is accurately described for the recorded environments. The statement about the skip reason is supported by the registered expression and implementation together with the observed skip.
- **CUDA compilation coverage.** I also compared the two existing clean CUDA build logs with the tracked `.cu` paths. Both logs contain compilation entries for all 46 tracked CUDA translation units. The proposed successor builds preserve that coverage and the release-provider options.

## Previous non-blocking observations

| Previous observation | Current state |
|---|---|
| Development-machine timing | **Superseded in part.** The lead-authorised change removes the obsolete machine-specific bound and explains why. Full remote CPU timing remains outstanding and gives rise to F23. |
| Failed ONCE-110 and ONCE-WARM-110 rounds | **Open before glue.** The proposed command texts match the failures. Retain `config: gcc-15`, the required tested paths and support for all six affected claims. |
| Sanitizer baseline adjustment in `52b9b56` | **Closed.** No further change. The comparison remains exact and CI-110's `presets_resolved` passed at line 1042 of the once log. |
| HDF5 installation and version-reporting removal | **Closed for CTX-BUILD.** The provider-off workflow remains consistent with the lead decision. Provider-specific evidence belongs to the owning node. |
| Workflow comment about cache recovery after timeout | **Open, non-blocking.** `.github/workflows/build.yml:89–92` still promises recovery after timeout more strongly than the `if: always()` save step establishes. No current claim requires guaranteed recovery from a terminated runner. |
| Default brief size | **Open, operational only.** The requested default invocation again exceeded 60,000 characters. Repeating it with `--limit 100000` produced the specified review subject. |

Two related source comments remain non-blocking.

- `cmake/cuda/ImceCudaToolchain.cmake:15` retains the historical module-reading reference to 4.5.1. It is separate from the corrected execution claim.
- `cmake/cuda/tests/ImceCudaToolchainTest.cmake:27–29` still describes another CMake version as failing the fixture. The implemented behaviour is now a skip. The production assertion and test registration are correct.

## Evidence and successor review

### Newly committed records

I verified the source hashes for both new records and the recorded size of GCC-111's raw log.

| Record | Assessment |
|---|---|
| EVD-BUILD-REVIEW-159 | The saved report matches its recorded digest, reviewed commit, previous subject and return verdict. |
| EVD-BUILD-A1-GCC-111 | The raw log matches its SHA-256 and 148517-byte size. All 492 selected tests passed with exit status zero. Functional GCC evidence only for the present timing discussion. |

GCC-111's raw log names `e5fb860` as its remote checkout, while its record names `1e4f5e6`. I inspected the intervening changes. They consist of review records, run-log entries and successor bookkeeping. The tested implementation and claim specifications did not change between those commits.

GCC-111 predates the new FAST and CUDA specifications. It cannot discharge those revised specifications. I found no unsound new record.

### Planned successors

The stated successor criterion is appropriate, with the following qualifications.

| Failures | Required successor coverage |
|---|---|
| A1-GCC-69/81 | GCC 15 Debug, clean actual compiler-specific build directory, configure, build and complete legacy CPU suite. |
| A1-CLANG-69/81 | Clang 21 Debug with the equivalent complete coverage. |
| RELEASE-CLANG-69 | Clang 21 Release with the complete legacy CPU suite. |
| WERROR-CONTROL-6 | GCC 15 Debug, warnings-as-errors disabled, and the intended fixture detecting the successful warning build. |
| CMAKE325-26 | Actual CMake 3.25.2 configuration and build with GCC 15 Debug, followed by the full applicable layering test selection. |
| ONCE-110 and ONCE-WARM-110 | Identical commands and configuration, successful nonempty suites, current specifications and required path coverage. |
| CUDA-DEBUG-1 and CUDA-RELEASE-1 | Fresh clean toolkit-only builds preserving their respective provider settings and the stronger clean-tree condition. |

The old legacy commands removed `build/cpu-debug` or `build/cpu-release`. The retained presets now use compiler-suffixed directories. Successors should clean the directory the selected preset actually uses.

The CMake 3.25.2 round needs to identify the executable that actually performs the configure and build. The runner's pinned CMake 4.4.4 header alone does not establish a 3.25.2 rerun.

The WERROR inverted command accepts a nonzero CTest return. Check the resulting log for the intended fixture failure, so an unrelated failure cannot receive credit.

### Freshness and review subject

Three bookkeeping consequences remain important before gluing.

1. `CLM-BUILD-CUDA.yaml:91–99` still names DEBUG-2 and RELEASE-2 as the successors. The revised CUDA specification makes those records stale for this purpose. Successful DEBUG-3 and RELEASE-3 records must replace the named successors. An ordinary additional passing record cannot resolve an explicitly mapped failure.
2. CI-110 supports CHECKS and the previous FAST specification. Its historical observations remain valid, including the facts quoted in CUDA. It cannot be cited as fresh evidence for the revised FAST specification or as a CUDA-supporting result. Preserve the distinction when assembling the new evidence lists.
3. Adding or changing `retired_failures` changes the review subject even when every `claim_spec` remains frozen. `tools/imce_os/ops.py:361–368` includes those mappings in the subject, and `:1298–1316` requires the named successor to qualify. The final mappings and actual successor records therefore require independent review under the resulting subject.

These are prospective evidence obligations. I have not credited planned runs as completed results.

## Scope and conclusion

I reviewed the committed range `73459e1..5d63743ace36` and all three commit messages.

The seven changed paths are confined to CTX-BUILD's context, two claims, two evidence records, the saved review report and its run log. No production code, test implementation, expected value, workflow or layer target changed in this round.

The lead-directed A5 revision changes the performance requirement without weakening an executable test. I found no incremental layer-rule or engine-invariant regression.

This was a static independent review. I did not build the project or run CTest.

F22 is fixed. F23 is the sole blocking finding. The proposed CPU measurement can be corrected before the next test round while retaining the current claim wording.

VERDICT: return
