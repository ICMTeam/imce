SUBJECT: 310b3bfab08c93156505b8b29b9fd9462de91e5d23d3315c32a126a428e8541c

Reviewer: codex (codex exec --sandbox read-only, reasoning effort medium; it wrote none of the node). Local paths are shortened to <repo> and <home>.

## Findings ledger

| Finding | State |
|---|---|
| F1. GCC dependencies omit headers analysed by clang-tidy | Fixed. LLVM dependency scanning remains unchanged. |
| F2. A newly shadowing header can reuse a stale pass | Fixed. Rediscovery and regression coverage remain intact. |
| F3. Cache identifiers conflate distinct paths | Fixed. Path digest identifiers remain intact. |
| F4. The cache fixture does not establish failure exclusion or source invalidation | Fixed. Both assertions remain intact. |
| F5. Preset filters remove configuration-dependent layering checks | Fixed. The relocated filters retain their semantics. |
| F6. Parallel listing fixtures can interfere with the layering check | Fixed. The new fixtures use separate directories beneath the excluded fixture directory. |
| F7. Compiler-independent mutation tests remain outside the once suite | Withdrawn. A5 limits this obligation to CTX-BUILD's tests. |
| F8. The second scan can store a pass under obsolete configuration or compile commands | Fixed. Snapshot implementation and mutation coverage remain intact. |
| F9. A5's exclusive once-suite requirement contradicts the retained CPU presets | Fixed. Acceptance and preset filters remain consistent. |
| F10. The FAST claim incorrectly locates every runtime fixture tree beneath the build fixture directory | Fixed. The qualification remains intact. |
| F11. Historical failures remain unresolved under the binding evidence rules | Withdrawn as a phase-1 blocker. The validator requires an existing passing successor. Replacement and independent review remain mandatory in phase 2. |
| F12. The jobs test rejects a valid one-job configuration | Fixed. The effective processor default and independent regression case remain intact. |
| F13. Wrong-major refusal is deferred until after CUDA compiler identification | Open. The early check works for an explicit executable path but can miss the compiler CMake actually selects. |
| F14. The host compatibility guard does not establish its full claim | Fixed. The guard is inside the CUDA condition, and the expanded host checks cover macro leakage, names and numerical results. |
| F15. A6 requires both CUDA presets to build, but the new claim covers compilation only for Release | Fixed. The proposed claim explicitly requires both builds. |
| F16. The pinned-major control mistakes toolkit discovery for an attempted compilation | New, blocking. |

## Blocking findings

### F13 — The early check can miss the compiler selected by CMake

`cmake/cuda/ImceCudaToolchain.cmake:81–104`  
`cmake/cuda/tests/ImceCudaToolchainTest.cmake:93–99`  
`research/claims/CLM-BUILD-CUDA.yaml:10–14`

The new helper treats `CUDACXX` as a single executable name. CMake supports a compiler command containing arguments and separates the program from its arguments using `get_filename_component(... PROGRAM PROGRAM_ARGS ...)`. The installed CMake 4.4 implementation does this in `CMakeDetermineCUDACompiler.cmake:22–30`.

CMake's default compiler search also includes directories containing already enabled compilers and a fallback under `CUDA_PATH/bin`. The helper's ordinary `find_program` search does not reproduce those rules.

**Failing scenario:** On a fresh configuration, leave `CMAKE_CUDA_COMPILER` unset and set `CUDACXX="nvcc --use_fast_math"` with a CUDA 11.8 executable on `PATH`. The helper searches for an executable literally named `nvcc --use_fast_math`, finds none and skips the early check. CMake resolves `nvcc` and its argument separately. Identification can then fail against GCC 14 before the deferred IMCE diagnostic.

Conversely, an absolute `CUDACXX` containing arguments causes the helper to try executing the entire command string as a filename, potentially refusing a valid CUDA 12 compiler.

All three new configuration fixtures supply an explicit absolute `CMAKE_CUDA_COMPILER`, so they bypass this discrepancy.

**Fix:** Resolve the compiler using selection semantics consistent with the pinned CMake, including supported compiler arguments and fallback search locations, or explicitly bind CMake to the executable selected and checked while preserving compiler arguments. Add production-path fixtures for `CUDACXX` with arguments and for default discovery, including a wrong-major case that requires the IMCE diagnostic before identification.

### F16 — The pinned-major control does not establish that compilation was attempted

`cmake/cuda/tests/ImceCudaToolchainTest.cmake:80–90,104–108`  
`cmake/tests/CMakeLists.txt:513–522`  
`research/claims/CLM-BUILD-CUDA.yaml:25–30`

The fake compiler creates `attempted` for every invocation whose first argument is not `--version`. The control accepts the presence of that file as proof that CMake asked the fake compiler to compile.

CMake 4.4 invokes nvcc for toolkit discovery before compiling its identification source. `Internal/CMakeCUDAFindToolkit.cmake:112–120` executes `nvcc -v __cmake_determine_cuda`. Its subsequent library-root checks at lines 139–149 can terminate configuration before `CMakeDetermineCUDACompiler.cmake:163` requests compilation of `CMakeCUDACompilerId.cu`.

**Failing scenario:** The fake reports release 12.9 successfully. CMake invokes it with `-v __cmake_determine_cuda`. The fake writes `attempted` and exits unsuccessfully. With no suitable `nvvm/libdevice` directory, CMake terminates toolkit discovery. The control passes even though no compilation was requested.

This is a concrete false positive for the new claim's explicit assertion that the fake is asked to compile.

**Fix:** Distinguish toolkit-discovery invocations from actual compilation. Provide sufficient fake toolkit structure or discovery output to reach the compiler-identification source, and create the compilation marker only when that source is supplied. Require that marker in the positive control. Retain a separate marker for unexpected non-version invocations in the wrong-major cases so their existing early-refusal assertion remains strong.

## Phase-2 evidence and non-blocking observations

- **F11:** `tools/imce_os/model.py:1428–1431` confirms that a nonexistent successor cannot be reserved. The previous recommendation to reserve an identifier was incorrect. The proposed phase-2 sequence is sound provided the passing replacement result is recorded, `retired_failures` is updated, and the changed subject receives independent review before sealing. CI-109 still cannot resolve CI-6 on the present content.
- **F14:** The independent macro comparison and six typed function-pointer calls address the prior finding on the specified glibc 2.43 host. The original direct numerical checks remain in place.
- **F15:** `research/claims/CLM-BUILD-CUDA.yaml:32–35` now requires both Debug and Release compilation, with every provider enabled for Release. Execution remains outstanding.
- The previous diagnostic-regex observation at `cmake/tests/CMakeLists.txt:499–506` remains non-blocking. The literal semicolon still truncates the intended suffix during list parsing.
- The default brief exceeds its 60,000-character limit. Repeating the requested command with `--limit 100000` produced the specified subject.
- The recorded review-154 report's SHA-256 matches `EVD-BUILD-REVIEW-154`. Its failure verdict, reviewed commit and run-log entry agree.

## Acceptance and scope

| Item | Assessment |
|---|---|
| A1 — CPU presets | Existing coverage retained. |
| A2 — Layer targets and discovery | No regression identified in the incremental changes. |
| A3 — CI and policy enforcement | Existing fixtures retained. Replacement CI evidence and successor review remain phase-2 obligations. |
| A4 — Attribution | Vendored-copy and NOTICE checks remain intact. |
| A5 — Timing, caching and suite selection | Existing checks retained. The new configuration fixtures are registered in the once suite with distinct work directories. |
| A6 — Pinned CUDA toolchain | F13 and F16 prevent acceptance. F14 and F15 are addressed. |

I reviewed the committed range `e46345058be0..851f7c9bf094`, including commits `8e81f60`, `1d9ac80` and `851f7c9`, against the generated brief and previous findings. The incremental changes are confined to BUILD-owned CMake files and the node's research records. I found no additional weakened test, layer violation or engine-invariant regression.

I did not build the project or run CTest. The phase-2 CUDA builds, timing measurements, CI replacement and integration results remain unverified.

VERDICT: return
