SUBJECT: b1299e81a6fe2e847a4d63494a83fd7188f208bec1b5bc2cd2f7194460e8d0b5

Reviewer: codex (codex exec --sandbox read-only, reasoning effort high; it wrote none of the node). Local paths are shortened to <repo> and <home>.

Both eleventh-review findings are resolved at `1b25636`. The driver-stub case maps to `kUnavailable`, and `Fence(kHost)` documents its behavior across threads. The diff stays within the node’s outputs and permitted research records. I reviewed A1–A3 by static inspection. CPU and RTX 3060 execution evidence remains pending.

1. **The `ParallelFor` header gives the wrong error for a case A1 tests.** It says a device request from a host-compiled translation unit returns `kUnavailable`. In the CPU-only build, `ParallelFor(kDevice, -1, …)` returns `kInvalidArgument`, and a listed host view returns `kMemoryAccess`. The tests require both results. Scope the `kUnavailable` statement to calls that pass argument and space validation, and preserve errors observed by the device query. [parallel.h:8](<repo>/foundation/runtime/include/imce/foundation/runtime/parallel.h:8) · [parallel.h:210](<repo>/foundation/runtime/include/imce/foundation/runtime/parallel.h:210)

2. **A rejected `Copy` does not perform its documented device wait.** Launch device work, then copy into a differently sized device buffer. `Copy` returns `kShape` before reaching synchronization, so work can still be outstanding. Qualify the wait in the header and interface as applying after validation succeeds. Also state that a failure reported after the transfer can leave the destination modified. [buffer.h:390](<repo>/foundation/runtime/include/imce/foundation/runtime/buffer.h:390) · [buffer.h:410](<repo>/foundation/runtime/include/imce/foundation/runtime/buffer.h:410) · [runtime.cc:272](<repo>/foundation/runtime/src/runtime.cc:272) · [runtime.json:27](<repo>/research/interfaces/runtime.json:27)

3. **The public reduction and linear-combination equations violate Documentation Standard §2.2.** Both render as inline code. Put the sum and componentwise equation in Doxygen `@f$` math delimiters. [parallel.h:247](<repo>/foundation/runtime/include/imce/foundation/runtime/parallel.h:247) · [parallel.h:319](<repo>/foundation/runtime/include/imce/foundation/runtime/parallel.h:319) · [DOCUMENTATION_STANDARD.md:69](<repo>/docs/DOCUMENTATION_STANDARD.md:69)

One non-blocking build-policy discrepancy lies outside the claimed configurations. With `IMCE_WARNINGS_AS_ERRORS=OFF`, the CUDA tests still promote warnings to errors in both nvcc and its host compiler. Gate the two error-promotion flags on the existing option. [CMakeLists.txt:76](<repo>/foundation/runtime/CMakeLists.txt:76) · [ImceBuild.cmake:57](<repo>/cmake/ImceBuild.cmake:57)

VERDICT: return
