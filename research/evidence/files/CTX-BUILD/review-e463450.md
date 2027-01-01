SUBJECT: f999cac6c3921dc65881fd533d64f1960e588b7bb4263c89bf2878ff5af50eb3

Reviewer: codex (codex exec --sandbox read-only, reasoning effort medium; it wrote none of the node). Local paths are shortened to <repo> and <home>.

## Findings ledger

| Finding | State |
|---|---|
| F1. GCC dependencies omit headers analysed by clang-tidy | Fixed. LLVM dependency scanning is unchanged. |
| F2. A newly shadowing header can reuse a stale pass | Fixed. Rediscovery and regression coverage remain intact. |
| F3. Cache identifiers conflate distinct paths | Fixed. Path digest identifiers remain intact. |
| F4. The cache fixture does not establish failure exclusion or source invalidation | Fixed. Both assertions remain intact. |
| F5. Preset filters remove configuration-dependent layering checks | Fixed. The relocated filters preserve their previous semantics. |
| F6. Parallel listing fixtures can interfere with the layering check | Fixed. The new fixtures also use the excluded fixture directory. |
| F7. Compiler-independent mutation tests remain outside the once suite | Withdrawn. A5 limits this obligation to CTX-BUILD's tests. |
| F8. The second scan can store a pass under obsolete configuration or compile commands | Fixed. Snapshot implementation and mutation coverage remain intact. |
| F9. A5's exclusive once-suite requirement contradicts the retained CPU presets | Fixed. Acceptance and preset filters remain consistent. |
| F10. The FAST claim incorrectly locates every runtime fixture tree beneath the build fixture directory | Fixed. The qualification remains intact. |
| F11. Historical failures remain unresolved under the binding evidence rules | Open again. CI-109 passed the previous round, but the named successor is stale for this subject. |
| F12. The jobs test rejects a valid one-job configuration | Fixed. The effective processor default and independent regression case remain intact. |
| F13. Wrong-major refusal is deferred until after CUDA compiler identification | New, blocking. |
| F14. The host compatibility guard does not establish its full claim | New, blocking. |
| F15. A6 requires both CUDA presets to build, but the new claim covers compilation only for Release | New, blocking. |

## Blocking findings

### F11 — The named CI successor cannot discharge CI-6 on the new content

`research/claims/CLM-BUILD-CHECKS.yaml:38–47`  
`tools/imce_os/ops.py:1278–1308`

The previous round correctly recorded `EVD-BUILD-CI-109` as a passing successor. Its tested inputs include the previous root `CMakeLists.txt`, `CMakePresets.json` and `cmake` content. All three have changed.

The evidence rules require the named successor to satisfy current-content and specification checks. An otherwise qualifying new CI run under a different evidence identifier cannot resolve CI-6 while the declaration continues to name CI-109.

**Failing scenario:** Phase 2 records a successful replacement workflow on the new content and cites it in CHECKS. The historical failure remains unresolved because `resolved()` consults only CI-109 for CI-6.

**Fix:** Reserve the new successor identifier and update `retired_failures` and its reason before the next review. Record the qualifying workflow result under that identifier in phase 2. The declaration is part of the review subject, so changing it requires another review.

The outstanding execution itself is expected in phase 2. The blocking issue is the committed successor selection.

### F13 — The wrong-major check runs too late to guarantee the specified diagnostic

`cmake/cuda/ImceCudaToolchain.cmake:66–75`  
`foundation/runtime/CMakeLists.txt:39–44`  
`cmake/cuda/tests/ImceCudaToolchainTest.cmake:36–46`  
`research/claims/CLM-BUILD-CUDA.yaml:10–18`

The implementation schedules `_imce_check_enabled_cuda` at the end of root configuration. The layers first call `enable_language(CUDA)`, which performs compiler identification and compilation checks.

A wrong-major compiler can fail those checks before CMake reaches the deferred call.

**Failing scenario:** Configure the CUDA preset with the 11.8 compiler represented by the negative fixture and the preset's GCC 14 host compiler. An unsupported-host-compiler failure during identification terminates configuration before IMCE emits its promised CUDA 12 diagnostic.

The fixture bypasses this ordering entirely. It invokes `imce_check_cuda_major()` directly on a script that implements only version reporting. It would continue to pass if the production deferred registration were deleted.

**Fix:** Check the selected CUDA compiler's reported major before compiler identification can terminate configuration, while retaining a check that the enabled compiler is the intended one. Exercise the production configuration path with a wrong-major fixture that reports its version successfully and fails if compilation is attempted. Require the IMCE diagnostic.

### F14 — The host guard does not establish that the header defines nothing of its own

`cmake/cuda/imce_cuda12_glibc_compat.h:14–21`  
`cmake/cuda/tests/compat_inert.cc:11–21`  
`research/claims/CLM-BUILD-CUDA.yaml:12–15`

The claim says the force-included header defines nothing of its own outside nvcc. The header unconditionally defines `IMCE_CMAKE_CUDA_IMCE_CUDA12_GLIBC_COMPAT_H_` on the host.

The test checks only the activation marker and four numerical evaluations. It does not check the complete claimed absence of definitions or establish that the function names were preserved.

**Failing scenario:** The current host compilation already receives the include-guard definition. Additionally, an accidental host-side definition such as `#define sinpi(x) 1.0` placed after the math declarations could satisfy the numerical assertion without preserving the function name.

**Fix:** Explicitly exclude the conventional include guard from the claim, or place the guard inside the nvcc-only condition. Check for leakage of the compatibility definitions and renaming macros on the host. Require the four named functions to remain addressable with their expected types as well as retaining the independent numerical checks.

### F15 — The proposed evidence obligation omits the CUDA Debug build

`research/contexts/CTX-BUILD.yaml:48–55`  
`research/claims/CLM-BUILD-CUDA.yaml:5–7,20–23`  
`cmake/tests/ImcePresetsResolved.cmake:49–60,77–88`

A6 requires the CUDA presets to build with the pinned toolchain. The new claim checks the compiler settings of both presets but states an actual compilation obligation only for `cuda-gcc-release`.

The resolved-preset fixture deliberately uses `project(PresetsResolved NONE)`. It cannot establish that CUDA identification, compilation or linking succeeds in Debug.

**Failing scenario:** A CUDA source or compile option fails exclusively in Debug while the Release build succeeds. Both presets still resolve to their expected cache variables, and every compilation obligation currently stated in CLM-BUILD-CUDA can pass.

**Fix:** Extend the claim and phase-2 evidence plan to configure and build both `cuda-gcc-debug` and `cuda-gcc-release` with the pinned toolkit and CUDA host compiler. The all-provider integration obligation can remain specifically attached to Release.

## Non-blocking observations

- `cmake/tests/CMakeLists.txt:499–506` splits each negative fixture specification into a CMake list. The literal semicolon preceding `.*nvcc` splits the intended diagnostic regex again. `list(GET _parts 3 _regex)` therefore retains only the prefix. This still checks the common diagnostic promised in the claim, but loses the intended distinction between wrong-version and missing-release diagnostics. Preserve the full regex using a separate argument or an escaped separator.
- The ADR amendment and GPU-host documentation changes are outside the literal output paths listed in `research/contexts/CTX-BUILD.yaml:12–19`. They correspond to the stated lead-directed toolchain amendment. Record their ownership or one-time migration explicitly for scope consistency.
- The default brief command exceeds its 60,000-character limit. Repeating it with `--limit 100000` produced the requested review subject.
- Phase-2 CUDA, timing and integration results remain outstanding as expected. I have not independently established their outcomes.

## Acceptance and scope

| Item | Assessment |
|---|---|
| A1 — CPU presets | Existing coverage retained. |
| A2 — Layer targets and discovery | No regression identified in the BUILD changes. |
| A3 — CI and policy enforcement | Existing fixtures retained. F11 prevents the current successor declaration from resolving the historical failure. |
| A4 — Attribution | Vendored-copy and NOTICE checks remain intact. |
| A5 — Timing, caching and suite selection | Existing checks retained. The relocated preset filters preserve suite selection. |
| A6 — Pinned CUDA toolchain | F13–F15 prevent acceptance. |

I reviewed the committed range `920b4fbab3eb..e46345058be0`, distinguishing `fdf3f2a` and `b4593b9` from the intervening merged and other-owner changes. The preset baseline reflects the intended CUDA host compiler change, and the independent major-version expectation and flag-order checks are useful. I found no additional layer or engine-invariant regression attributable to the BUILD implementation.

I did not build the project or run CTest.

VERDICT: return
