SUBJECT: 3e7bcb557f882d23c40509975da669710ebcc77301fe27f798d3a87e9e870917

Reviewer: claude-reviewer (a fresh agent given only the brief, the diff and AGENTS.md; it wrote none of the node). Local paths are shortened to <repo> and <scratch>.

I reviewed committed HEAD ac10920 (`git log aaaf050..HEAD`). HEAD and the tracked tree did not change while I worked. The only uncommitted change is `.claude/settings.json`, which I ignored as instructed.

## Findings

### 1. A link library named `<artifact>.N`, for a lower-layer shared library that has no version, is accepted without its file being checked. This lets a layer link a higher layer's archive through a symbolic link, or link a prebuilt file inside the project. Reproduced.

**Where.** `_imce_library_allowed` in `cmake/ImceCheckLayering.cmake` (about line 510):
```cmake
if(NOT token IN_LIST _artifacts AND token MATCHES "^(.*\\.so)(\\.[0-9]+)+$"
   AND CMAKE_MATCH_1 IN_LIST _artifacts)
  set(token "${CMAKE_MATCH_1}")
endif()
```
After this rewrite the check looks only at the artifact `libx.so`: its owner, and `_imce_unaliased` on it. The file the linker actually reads, `libx.so.N`, is never examined. Nothing checks that:
- it is the end of `libx.so`'s version chain;
- it is not a symbolic link;
- it is an artifact at all.

The build-tree symlink search does not cover this case, because an artifact's output directory may lie in the source tree. The claim refuses only a build directory outside the build tree, not an artifact directory.

**Why it contradicts the claim.**
- CLM-BUILD-LAYERS says the check fails on "a link library that is a higher layer's artifact or an artifact reached through a symbolic link".
- build.json says link libraries are limited to artifacts reached without a symbolic link, "a versioned shared library by its real file name too", plus system `-l`, run paths and absolute paths outside the project.
- `libfz.so.1` is not the real file of any versioned library. The route is not covered by any listed limitation either: it is a link library inside the project, not a custom-command output, not a configure-time copy, and not a library outside the project.

**Reproduction A (symbolic link to the higher layer's artifact).** All of this is in a scratch copy of `cmake/fixtures/project`, under `<S>=<scratch>/reviewer39/ev1`.
1. Add `project/h.cc` containing `// SPDX-License-Identifier: Apache-2.0` and `int fixture_h() { return 1; }`.
2. Create the link: `mkdir project/foundation/out && ln -s <S>/b/kernels/libimce_kernels.a project/foundation/out/libfz.so.1`.
3. Append to `project/CMakeLists.txt`:
   ```cmake
   add_library(fz SHARED "${CMAKE_CURRENT_SOURCE_DIR}/h.cc")
   set_target_properties(fz PROPERTIES LIBRARY_OUTPUT_DIRECTORY "${CMAKE_CURRENT_SOURCE_DIR}/foundation/out")
   add_library(fzimp SHARED IMPORTED)
   set_target_properties(fzimp PROPERTIES IMPORTED_LOCATION "${CMAKE_CURRENT_SOURCE_DIR}/foundation/out/libfz.so.1")
   target_link_libraries(imce_foundation PRIVATE fz fzimp)
   ```
4. Make foundation call kernels code:
   - `foundation/src/foundation.cc` becomes `int FixtureKernels(); int FixtureFoundation() { return FixtureKernels() * 0; }`.
   - `foundation/probe/tests/probe_test.cc` returns `FixtureFoundation()`.
5. Run `cmake -S project -B b -DIMCE_CMAKE_DIR=<repo>/cmake -DCMAKE_CXX_COMPILER=g++-15 -G Ninja`, then `cmake --build b --target imce_kernels` (the link must not dangle on the very first build), then `cmake --build b`, then `ctest --test-dir b`.

Observed:
- `imce_foundation_link`'s link line in `build.ninja` ends with `.../foundation/out/libfz.so .../foundation/out/libfz.so.1`.
- `nm` on `imce.foundation.probe.probe_test` shows `T FixtureKernels()`: the foundation layer resolved kernels code through the link.
- `imce.build.layering ... Passed`, and 5/5 tests passed.

**Reproduction B (clean build, no ordering step).** Same as A, except `project/foundation/out/libfz.so.1` is a regular file: a copy of the kernels archive, standing in for any committed prebuilt binary.
- From an empty build directory, `cmake -S ... && cmake --build b && ctest --test-dir b` gives build exit 0.
- `FixtureKernels` is linked into the foundation test, and `imce.build.layering` passes (100% of 5 tests).

**Control.** The same file renamed `libother.so`, with the IMPORTED_LOCATION updated to match, is refused: "imce_foundation_link has the raw argument '.../foundation/out/libother.so', which is not on the allowlist". So the `.so.N` rewrite is the only hole.

**Fix (suggestion).** Accept `<artifact>.N...` only when its real path equals the real path of the artifact, i.e. the end of the artifact's own version chain, which `_imce_unaliased` has already vetted. Otherwise treat it like any other non-artifact path in the project and refuse it. Adding a deliberately failing fixture for this would keep the route closed.

### Wording of the latest commit
Apart from finding 1, the new wording matches the check. I compared the claim and build.json against `_imce_on_version_chain`, `_imce_unaliased` and the build-tree search. Each says the same thing:
- a link of the version-link shape is accepted only on a shared library or executable the codemodel lists;
- for a shared library that shape is `libx.so[.N...] -> libx.so.N...`, either directly or as a chain judged link by link;
- for an executable it is `x -> x-N...`, and it must end at a regular file;
- the link must lead to a file beside it that is no target's artifact;
- whether CMake made the link is explicitly not checked.

## What I verified
- **A1 (GCC):** I built HEAD from `git archive` in scratch with `CXX=g++-15 cmake --preset cpu-debug -B <scratch>/bg`, then `cmake --build` and `ctest`. Compiler GNU 15.2.0; 100% of 104 tests passed.
- **A1 (Clang):** I did not re-run Clang myself. The round-41 logs show Clang 21.1.8 with 104/104 passing, and GNU 15.2.0 with 104/104.
- **Repository state:** `tools/imce-os validate` returns OK.
- **Evidence binding:** the round-41 records are bound to 997ca23, but HEAD changes no code since then. That leaves the tested-input hash of `research/interfaces/build.json`, which I did not compare against HEAD, and it is the file HEAD did change.
- **A2:** sound in structure, but it is not met as claimed because of finding 1. The route lets the foundation layer link kernels code while `imce.build.layering` passes.
- **A3, A4:** not re-audited in depth this round. I found no change to them since review 38, which covered them.

VERDICT: return
