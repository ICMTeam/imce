SUBJECT: a34a533ce5df38faeeafa4f7b87ec79fc687bced6d8e4944b78a08e75ec87bb3

Reviewer: claude-reviewer (a fresh agent given only the brief, the diff and AGENTS.md; it wrote none of the node). Local paths are shortened to <repo> and <scratch>.

I reviewed committed HEAD a828e5b. It did not change while I worked, and the working tree differs only in `.claude/settings.json`, which is out of scope.

## Findings

### 1. The unsearched fixture directory still lets a foundation artifact stand for another target's output (A2; reproduced)

**What the commit does.** It refuses a target whose *build directory* lies in `<build>/cmake/tests/fixtures`. It does not refuse a target whose *artifact* is written there.

**Why that matters.** Two existing rules depend on each other:
- `_imce_unaliased` accepts an artifact that is itself a `libx.so -> libx.so.N` name link to a file beside it.
- The only thing that rejects such a link when `libx.so.N` is another target's artifact is the build-tree link search (rule 3).

That search no longer looks inside the fixture directory, and any target can put its artifacts there through `LIBRARY_OUTPUT_DIRECTORY`. So the route the claim lists as checked is open: "a link library that is ... an artifact reached through a symbolic link (a shared library's name link to its versioned file aside)". The claim also says "a target of the project built inside it is refused", but a target whose artifact is produced there is not refused.

**Reproduction.**
1. Copy `cmake/fixtures/project` to `<scratch>/reviewer25/ev1`.
2. Add `kfake/kfake.cc`:
   ```
   // SPDX-License-Identifier: Apache-2.0
   int FixtureFoundationHelper() { return 42; }
   int FixtureKernelsReached() { return 7; }
   ```
3. Append to `CMakeLists.txt`:
   ```cmake
   if(IMCE_EV STREQUAL "ARTIFACT_IN_FIXTURE_DIR")
     set(_out "${CMAKE_BINARY_DIR}/cmake/tests/fixtures/out")
     file(MAKE_DIRECTORY "${_out}")
     if(NOT IS_SYMLINK "${_out}/libf.so")
       file(CREATE_LINK "libf.so.1" "${_out}/libf.so" SYMBOLIC)
     endif()
     add_library(fixture_fshared SHARED "${CMAKE_CURRENT_SOURCE_DIR}/nested_helper/helper.cc")
     set_target_properties(fixture_fshared PROPERTIES LIBRARY_OUTPUT_DIRECTORY "${_out}" OUTPUT_NAME f)
     target_link_libraries(imce_foundation PUBLIC fixture_fshared)
     add_library(fixture_kshared SHARED "${CMAKE_CURRENT_SOURCE_DIR}/kfake/kfake.cc"
                 "${CMAKE_CURRENT_SOURCE_DIR}/kernels/src/kernels.cc")
     set_target_properties(fixture_kshared PROPERTIES LIBRARY_OUTPUT_DIRECTORY "${_out}" OUTPUT_NAME f SUFFIX ".so.1")
     add_dependencies(fixture_kshared fixture_fshared)
   endif()
   ```
4. Run:
   ```
   cmake -S ev1 -B ev1b -G Ninja -DCMAKE_CXX_COMPILER=g++-15 -DIMCE_CMAKE_DIR=<repo>/cmake -DIMCE_EV=ARTIFACT_IN_FIXTURE_DIR
   cmake --build ev1b
   ctest --test-dir ev1b -R imce.build.layering
   ```

**Observed.**
- The build succeeds.
- `ev1b/cmake/tests/fixtures/out/libf.so -> libf.so.1`.
- `nm -D libf.so` lists `FixtureKernels`, `FixtureKernelsReached` and `FixtureFoundationHelper`.
- `imce.build.layering` passes with "ImceCheckLayering: foundation;kernels link only downwards".
- `imce_foundation_link` links `cmake/tests/fixtures/out/libf.so` with an rpath to that directory.
- A program linked against foundation's `libf.so` that calls `FixtureFoundationHelper()` exits 42. That value comes from the library built from `kernels/src/kernels.cc` plus `kfake.cc`; `helper.cc` returns 1.

So foundation's listed artifact is in fact kernels-side code, and the check passes. This is the same class as the REVERSED_ALIAS and ALIASED_LIBRARY fixtures.

**Control.** I made the same change with `_out` set to `${CMAKE_BINARY_DIR}/out` (copy `ev2`). There `imce.build.layering` fails with "The build tree has a symbolic link, which may make one file stand for another", so the fixture-directory skip is the only cause.

**Possible fix.** Refuse any target artifact that lies in the fixture directory too, or never accept a name link there. The FIXTURE_DIRECTORY fixture covers only `add_subdirectory` into that directory, not `*_OUTPUT_DIRECTORY`.

No other defects found.

## What I verified

- **Review 32's fix.** A `CMakeCache.txt` no longer prunes the search. The rewritten FAKE_CACHE fixture fails on the link next to the fake cache, and FIXTURE_DIRECTORY fails with "Target fixture_fhelper is built inside the directory of the test fixtures' builds". Both pass as expected-fail tests under both compilers.
- **Fixture build location.** `cmake/tests/CMakeLists.txt` builds fixtures in `${CMAKE_CURRENT_BINARY_DIR}/fixtures`, which is `<build>/cmake/tests/fixtures`. The repository itself defines no target there, so a normal project does not fail because of the new rule.
- **The `find -path` pattern** escapes the glob metacharacters `[]*?\`.
- **A1.** `cmake --preset cpu-debug -B <scratch>`, build, and `ctest -j8` on HEAD pass 97/97 with g++-15 (GNU 15.2.0) and with clang++-21 (Clang 21.1.8). Everything was built in scratch, and the repository was left unmodified.
- **Evidence logs.** The round-35 logs show the stated compilers and 97/97 (69 tests on the CMake 3.25 run).
- **Other routes.** Apart from finding 1, the other routes I examined through a link planted in the fixture directory are caught elsewhere:
  - object files are refused, because the build directory may not be there;
  - sources and link libraries are refused by `_imce_unaliased` and the "not an artifact" test;
  - include directories and run paths are judged by their real paths.

  A configure-time hard link or copy falls under the claim's listed limitation for configure-time copies.

VERDICT: return
