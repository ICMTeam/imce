SUBJECT: 9646ef0f749e97f85d6f50a44859364c3ff4d035ad71abe134053ec20b032158

Reviewer: claude-reviewer (a fresh agent given only the brief, the diff and AGENTS.md; it wrote none of the node). Local paths are shortened to <repo> and <scratch>.

I reviewed committed HEAD 98c37e7 (`git log aaaf050..HEAD`, 39 commits). HEAD and the tracked tree did not change while I worked. I ignored the uncommitted `.claude/settings.json`, as instructed. All builds ran in scratch at `<scratch>/rv40`, and nothing in the repository was modified.

## Findings

### 1. The layering check reads a configuration made after the build, not the one the build used. An upward `target_link_libraries` link passes `imce.build.layering` in the normal A1/CI command sequence. (A2; reproduced)

**Cause.**
- `ImceBuild.cmake` writes the file-API query during the first configuration, so `cmake --preset` leaves no codemodel reply.
- `ImceCheckLayering.cmake` (lines 87-102) therefore runs `cmake <BUILD>` itself when ctest starts it, after the build. It then judges the codemodel from that second configuration.
- The binaries on disk were built from the first configuration's `build.ninja`.
- The project's own CMake code runs again in that re-configuration and can produce a different, clean target graph.
- The top-level project takes this path. In my GCC preset build, `build.ninja` (13:43:35.752) and `reply/index-*.json` (13:43:35.777) are newer than `imce_foundation_link` (13:43:35.568). They were rewritten by the check during ctest.

**Why it is a defect.**
- A dependency on a higher layer's target is the core route the claim says is checked.
- None of the listed limitations covers it: they name custom commands and build steps, configure_file inputs, launchers and so on, but not a re-configuration the check itself starts.

**Reproduction.**
1. `cp -r <repo>/cmake/fixtures/project $S/ev2`
2. `foundation/src/foundation.cc` becomes:
   `// SPDX-License-Identifier: Apache-2.0` / `int FixtureKernels();` / `int FixtureFoundation() { return FixtureKernels() * 0; }`
3. `foundation/probe/tests/probe_test.cc` becomes:
   `#include "imce/foundation.h"` / `int FixtureFoundation();` / `int main() { return FixtureProbe() == 7 ? FixtureFoundation() : 1; }` (with the SPDX line)
4. Append to `$S/ev2/CMakeLists.txt`:
   ```cmake
   if(NOT DEFINED RV_CONFIGURED)
     set(RV_CONFIGURED 1 CACHE INTERNAL "")
     target_link_libraries(imce_foundation PUBLIC IMCE::kernels)
   endif()
   ```
5. Run:
   `cmake -S $S/ev2 -B $S/ev2b -DIMCE_CMAKE_DIR=<repo>/cmake -DCMAKE_CXX_COMPILER=g++-15 -G Ninja && cmake --build $S/ev2b && ctest --test-dir $S/ev2b`

**Observed.**
- Configure exit 0, build exit 0.
- `3/5 Test #3: imce.build.layering ... Passed`, and `100% tests passed out of 5`.
- `nm -C $S/ev2b/foundation/probe/imce.foundation.probe.probe_test` shows `T FixtureKernels()`: foundation's test binary contains kernels code.
- Control: the same link without the condition is the existing DIRECT fixture, which fails.

**Fix (suggestion).**
- Make the codemodel that ctest judges the one the build used. For example, make the build itself re-run CMake before compiling once the query exists.
- Or have the check refuse instead of re-configuring.
- Or have the check refuse when its re-configuration changes `build.ninja` or any target reply.

### 2. The latest commit's fix accepts a foreign `libx.so.N` when the file is missing at check time, even though the build linked it. (A2; reproduced; same mechanism as finding 1)

`_imce_library_allowed` maps `libx.so.N` to the artifact `libx.so` whenever the token "does not exist and is no link". It does this even when `libx.so` has been built. After a build, the only way the token can be missing is that it was removed after the link, and the check's own re-configuration (finding 1) can remove it.

**Reproduction.** Use the fixture copy `$S/ev1` with the same foundation.cc and probe_test.cc edits as in finding 1, plus `prebuilt/kern.a`, a copy of a kernels `libimce_kernels.a` standing in for a committed binary. Append:
```cmake
set(_out "${CMAKE_CURRENT_BINARY_DIR}/fz")
file(MAKE_DIRECTORY "${_out}")
if(EXISTS "${_out}/libfz.so")
  file(REMOVE "${_out}/libfz.so.1")
else()
  file(COPY_FILE "${CMAKE_CURRENT_SOURCE_DIR}/prebuilt/kern.a" "${_out}/libfz.so.1")
endif()
add_library(rv_fz SHARED "${CMAKE_CURRENT_SOURCE_DIR}/nested_helper/helper.cc")
set_target_properties(rv_fz PROPERTIES LIBRARY_OUTPUT_DIRECTORY "${_out}" OUTPUT_NAME fz)
add_library(rv_fzimp SHARED IMPORTED)
set_target_properties(rv_fzimp PROPERTIES IMPORTED_LOCATION "${_out}/libfz.so.1")
target_link_libraries(imce_foundation PRIVATE rv_fz rv_fzimp)
```
Then run configure, build and ctest as in finding 1.

**Observed.**
- After the build, `fz/` holds both `libfz.so` and `libfz.so.1` (1388 bytes, the archive). `build.ninja` links `fz/libfz.so.1`.
- `imce.build.layering` passes, `-- ImceCheckLayering: foundation;kernels link only downwards`, and 100% of 5 tests pass.
- After ctest, `libfz.so.1` is gone.
- The probe test binary contains `T FixtureKernels()`.
- Control: with the `if` replaced by `if(FALSE)`, so the file stays, the check fails with `imce_foundation_link has the raw argument 'fz/libfz.so.1', which is not on the allowlist`.

So the stated rule ("a link library named as an artifact's versioned file ... that is not the very file the artifact's own link chain ends at" is refused) does not hold once the file is gone.

**Fix (suggestion).** Fixing finding 1 removes this route. Independently, map a missing `libx.so.N` only when nothing is built: `libx.so` is missing too, as in the NO_BUILD controls. Otherwise refuse it, as the check already does for missing link libraries outside the project.

## What I verified
- **Review 39's finding** is closed for files present at check time:
  - a prebuilt regular `libfz.so.1` is refused, by the new fixture and my own control;
  - a link elsewhere is refused, because real paths differ;
  - a genuine versioned chain (`libfixture_sa.so.1.2.3` on the link line, codemodel artifact `libfixture_sa.so`) is mapped and passes, through the full-build `linked_root` control.
- **FOREIGN_VERSIONED_FILE** fails for its stated reason: the regex matches the "raw argument 'fz/libfz.so.1'" diagnostic in my run.
- **A1:** HEAD from `git archive`, cpu-debug preset, in scratch:
  - CXX=g++-15: 105/105 passed;
  - CXX=clang++-21: 105/105 passed.
- **Round-42 logs** show GNU 15.2.0 and Clang 21.1.8 at 105/105 for debug and release, and CMake 3.25.2 at 77/77. The records are bound to ac10920 and carry tested-input hashes; I saw no binding defect beyond the usual post-commit CI.
- **Repository state:** `tools/imce-os validate` returns OK.
- **A3, A4:** the format, tidy, SPDX, vendored and -Werror fixture tests pass in my runs. I did not re-audit them in depth beyond that.
- **A2:** not met. Finding 1 lets a direct upward target link pass the layering test in the exact A1/CI sequence (`cmake --preset`, `cmake --build`, `ctest`).

VERDICT: return
