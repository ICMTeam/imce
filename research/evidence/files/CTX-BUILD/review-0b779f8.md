SUBJECT: a4db4b66cbae8e3f15c9dc81723433af61943294c47b3fbaa52b33772baf31bb

Reviewer: codex (codex exec --sandbox read-only, reasoning effort medium; it wrote none of the node). Local paths are shortened to <repo> and <home>.

## Findings ledger

| Finding | State |
|---|---|
| F1. GCC dependencies omit headers analysed by clang-tidy | Fixed. The LLVM scanner and regression fixture remain intact. |
| F2. A newly shadowing header can reuse a stale pass | Fixed. Dependency rediscovery and shadowing tests remain intact. |
| F3. Cache identifiers conflate distinct paths | Fixed. Path digest identifiers and their regression test remain intact. |
| F4. The cache fixture does not establish failure exclusion or source invalidation | Fixed. Both checks remain intact. |
| F5. Preset filters remove configuration-dependent layering checks | Fixed. All four configuration logs demonstrate layering coverage. |
| F6. Parallel listing fixtures can interfere with the layering check | Fixed. Fixture isolation remains intact. |
| F7. Compiler-independent mutation tests remain outside the once suite | Withdrawn. A5 explicitly limits the labelling obligation to CTX-BUILD's tests. |
| F8. The second scan can store a pass under obsolete configuration or compile commands | Fixed. The snapshot implementation and mutation assertions remain intact. |
| F9. A5's exclusive once-suite requirement contradicts the retained CPU presets | Fixed. The acceptance text and preset filters remain consistent. |
| F10. The FAST claim incorrectly locates every runtime fixture tree beneath the build fixture directory | Fixed. The corrected statement remains unchanged. |
| F11. Historical failures remain unresolved under the binding evidence rules | **Open, blocking.** Four claims cannot be sealed with the current records. |

## F11. Historical failures prevent sealing

**Locations:** `research/claims/CLM-BUILD-CHECKS.yaml:35–43`, `CLM-BUILD-LAYERS.yaml:70–75`, `CLM-BUILD-NOTICE.yaml:13–15`, `CLM-BUILD-PRESETS.yaml:20–26`, `docs/OS.md:119–132`, `tools/imce_os/ops.py:960–962,1116–1148`.

I evaluated the repository's read-only `unresolved_failures` function against HEAD. It reports the following outstanding counterexamples.

| Historical evidence | Affected claims |
|---|---|
| EVD-BUILD-CI-6 | CHECKS |
| EVD-BUILD-WERROR-CONTROL-6 | CHECKS |
| EVD-BUILD-CMAKE325-26 | LAYERS, PRESETS |
| EVD-BUILD-A1-GCC-69, A1-CLANG-69, RELEASE-CLANG-69, A1-GCC-81, A1-CLANG-81 | CHECKS, LAYERS, NOTICE, PRESETS |

FAST has no unresolved failures.

**Failing scenario.** After attaching this review and setting the claims verified, `seal_claim` raises `StateError` for each of the four affected claims. The glue checks independently reject unresolved failures.

Round 107 uses different commands from the historical CPU-preset runs and names only 15 tested paths. The historical failures bind additional paths, including `tools` and `tests/os`. The warning control also changed configuration from `gcc-15-policy-off` to `gcc-15`. CI-58 does not match CI-6's command, and round 107 contains no matching CMake 3.25.2 result.

The binding rule requires a subsequent pass matching the failure's type, command and configuration, covering every previously tested path by name, on current specifications and content. Successful runs under different commands do not discharge that obligation.

**Fix.** Produce genuine matching reruns with the required path coverage and current claim specifications. Where a historical command is obsolete or contains outcome-specific wording that prevents honest reproduction, resolve that limitation through CTX-OS under independent review before sealing. Preserve the historical failures and do not misdescribe replacement commands. Confirm that `unresolved_failures` returns an empty list for all five claims.

## Record verification

The incremental diff contains 43 changed files, all research records. No CTX-BUILD output, acceptance item, claim statement or declared claim input changed. The five BUILD claim changes add evidence citations only.

I independently checked every newly added evidence record's source SHA-256 values, tested-input hashes, claim specifications, prerequisite exports and review subject against the current repository. Those checks passed. Every cited result names its supporting claim and covers its declared inputs.

CTX-OS's current health check returned no problems. Its validation source reports success, its test source reports 277 passing tests, and its independent review accepts the recorded subject.

### Local results

| Run | Passed | Wall time |
|---|---:|---:|
| GCC Debug | 267/267 | 225 s |
| GCC Release | 267/267 | 171 s |
| Clang Debug | 267/267 | 226 s |
| Clang Release | 267/267 | 136 s |
| Once, empty tidy cache | 82/82 | 569 s |

All five satisfy the stated 900-second local limit. The logs identify GCC 15.2.0 and Clang 21.1.8.

The warning-policy negative control is sound. `research/evidence/files/CTX-BUILD/werror-control-107.log:76–98` shows the warning build succeeding with the policy disabled, the expected-failure assertion detecting that success, and CTest returning 8. The control's passing verdict accurately describes its intended experiment.

### CI-58 and the GCC Release failure

I compared the five CI logs with their corresponding local test lists.

| CI job | Passed | Approximate duration | Limit |
|---|---:|---:|---:|
| GCC Debug | 267/267 | 5.5 min | 30 min |
| GCC Release | 266/267 | 3.7 min | 30 min |
| Clang Debug | 267/267 | 8.0 min | 30 min |
| Clang Release | 267/267 | 5.3 min | 30 min |
| Once | 82/82 | 28.8 min | 60 min |

All five logs identify checkout `639ac7b`. The subsequent commit `ef034b0` added records only.

The sole difference in passing test names is `imce.kernels.estimate.space.reference`. The GCC Release log records its failed assertions at lines 863–916 and the unsuccessful job exit at lines 1316–1332.

**CHECKS is supported on this point.** The workflow built and tested every stated CPU preset. The failed kernel test demonstrates execution of GCC Release. CHECKS makes no assertion that every repository test passed in CI.

**FAST is supported on this point.** All five jobs finished within their configured limits, including the failed job. The claim makes a timing assertion. The recorded failure was an assertion failure, with no timeout.

CI-58 explicitly scopes its passing command to the four successful jobs and preserves the fifth job's failure in its note and source. I find no additional blocking defect in that scoped verdict. It cannot establish a successful whole-workflow run or authorize integration with failing CI.

## Claim coverage

| Claim | Assessment of cited results |
|---|---|
| PRESETS | The four local configurations and once run demonstrate the stated passes in the recorded local environment. F11 remains. |
| LAYERS | The four configurations exercise the layer graph, link probes, controls and mutation fixtures. F11 remains. |
| CHECKS | The configuration runs, once suite, warning control and CI logs demonstrate the stated checks. F11 remains. |
| NOTICE | The once log records `imce.build.vendored` passing. The check compares the vendored files against pinned hashes and checks the NOTICE attribution. F11 remains. |
| FAST | The timings, suite selections, cache fixture, Ninja locking fixture and CI logs support the bounded statement. |

No test was weakened. The incremental changes introduce no layer or engine-invariant violation.

## Non-blocking observations

- CI-57's five sources are GitHub 404 responses and cannot independently substantiate its verdict. The correction is explicitly logged, CI-58 supplies the actual logs, and no claim cites CI-57. Preserve that distinction.
- The kernel owner's run log already documents the same failure from dispatch `51155620958`. It does not separately identify the later dispatch `51161125917`. The later failure is preserved in CI-58.
- The logs establish different local and CI outcomes with the same compiler version. They do not independently isolate the CPU as the cause of the numerical discrepancy.

I reviewed `25e5362..0b779f88d289`, its commit messages, the generated brief, implementation, fixtures and committed records. I did not build the project or run CTest.

VERDICT: return
