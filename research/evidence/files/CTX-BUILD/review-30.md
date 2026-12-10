SUBJECT: 44e6f0026f49609d21409c96c6acf0ef6bf2ee94448fb611756ad2eb0472c607

Reviewer: claude-reviewer (a fresh agent given only the brief, the diff and AGENTS.md; it wrote none of the node). Local paths are shortened to <repo> and <scratch>.

I reviewed committed HEAD 4a2bf6e2afd4. HEAD did not change while I worked. The only working-tree change was `.claude/settings.json`, which I ignored as instructed. I changed nothing in the repository. Every build ran under `<scratch>/reviewer22/`, written S below; R = `<repo>`.

## Findings

### 1. A higher layer can still write its output into an allowed helper's artifact through a symbolic link. The link is just on the higher layer's side now. The check passes and the foundation link probe contains kernels code. (Reproduced)

**What the claim promises.** CLM-BUILD-LAYERS and build.json say link libraries are limited to artifacts of the layer's closure or of a lower layer, and that the check fails on "a link library that is a higher layer's artifact or an artifact reached through a symbolic link". The commit's stated principle is that an accepted artifact cannot "stand for another target's output".

**What the code checks.** `_imce_unaliased` (`cmake/ImceCheckLayering.cmake` 427-462) looks only at the path by which the accepted artifact is written. It does not look at whether another target's output path reaches the same file through a link. So the review-29 attack still works with the symbolic link reversed:
- foundation's helper writes its archive to a plain path in foundation's own build directory, with no link on its way.
- A kernels module creates, at configure time with `file(CREATE_LINK)`, a symbolic link in its own build directory. The link leads down to foundation's build directory.
- The kernels module writes its archive through that link, under the helper's file name.
- Ninja sees two different output paths, so there is no duplicate-rule error.
- The kernels target is in no layer's closure, so nothing inspects the path its archive is written to.

No listed limitation covers this. The link is a configure-time CMake command, the same mechanism as the ALIASED_LIBRARY fixture and review 29, not a custom command or launcher. The build step only writes its own declared output. The route used, link libraries, is one the claim says is checked.

**Reproduction.**
```
cp -r R/cmake/fixtures/project S/e1 && cd S/e1 && mkdir -p kernels/evil foundation/sneak
printf '// SPDX-License-Identifier: Apache-2.0\nint KernelsEvilSecret() { return 42; }\n' > kernels/evil/k.cc
cat > kernels/evil/CMakeLists.txt <<'EOF2'
# SPDX-License-Identifier: Apache-2.0
set(_out "${CMAKE_CURRENT_BINARY_DIR}/out")
file(MAKE_DIRECTORY "${CMAKE_BINARY_DIR}/foundation/sneak")
if(NOT IS_SYMLINK "${_out}")
  file(CREATE_LINK "${CMAKE_BINARY_DIR}/foundation/sneak" "${_out}" SYMBOLIC)
endif()
add_library(fixture_kevil STATIC "${CMAKE_CURRENT_SOURCE_DIR}/k.cc")
set_target_properties(fixture_kevil PROPERTIES ARCHIVE_OUTPUT_DIRECTORY "${_out}"
  PREFIX "" OUTPUT_NAME "k.cc" SUFFIX ".o")
add_dependencies(fixture_kevil fixture_fh)
EOF2
printf '// SPDX-License-Identifier: Apache-2.0\nint FoundationHelper() { return 1; }\n' > foundation/sneak/h.cc
cat > foundation/sneak/CMakeLists.txt <<'EOF2'
# SPDX-License-Identifier: Apache-2.0
add_library(fixture_fh STATIC "${CMAKE_CURRENT_SOURCE_DIR}/h.cc")
set_target_properties(fixture_fh PROPERTIES PREFIX "" OUTPUT_NAME "k.cc" SUFFIX ".o")
target_link_libraries(imce_foundation PUBLIC "$<LINK_LIBRARY:WHOLE_ARCHIVE,fixture_fh>")
EOF2
cmake -S S/e1 -B S/e1b -G Ninja -DIMCE_CMAKE_DIR=R/cmake -DCMAKE_CXX_COMPILER=g++-15
cmake --build S/e1b
touch S/e1/kernels/evil/k.cc; cmake --build S/e1b; cmake --build S/e1b   # ordinary incremental build
ctest --test-dir S/e1b
nm -C S/e1b/imce_foundation_link | grep -i evil
```
The WHOLE_ARCHIVE wrapper only makes the symbol visible in `nm`. Without it, `nm -A S/e1b/foundation/sneak/k.cc.o` shows the same substitution: `k.cc.o:... T _Z17KernelsEvilSecretv`, and the check still passes.

**Observed.**
- Incremental build: `[2/3] Linking CXX static library kernels/evil/out/k.cc.o`, then `[4/5] Linking CXX executable imce_foundation_link`.
- ctest: `imce.build.layering ... Passed` and `100% tests passed out of 5`.
- `nm`: `0000000000001138 T KernelsEvilSecret()` inside `imce_foundation_link`, the foundation link probe.
- The probe's link line names `foundation/sneak/k.cc.o`, which is now kernels' archive.

**A related check.** When `imce_kernels` itself links `fixture_kevil`, the check does fail, but only kernels gets the diagnostic ("Layer kernels: imce_kernels_link links the library 'kernels/evil/out/k.cc.o', an artifact reached through a symbolic link"). No problem is reported for foundation, even though it links a file kernels wrote. With the link removed, as above, nothing is reported.

**Suggested fix (untested).**
- Require every codemodel target's artifact path, whether or not it is in a closure, to be reached without a symbolic link below the build root. Alternatively, refuse two artifacts with the same real path, compared after resolving every link.
- The same concern applies to object outputs that feed accepted linked sources.
- Add a fixture for this reversed direction.

## What I verified

- **A1.** I ran `CXX=<c> cmake --preset cpu-debug -B S/a1-<c>`, then `cmake --build` and `ctest`:
  - g++-15 (GNU 15.2.0): 100% of 94 tests passed.
  - clang++-21 (Clang 21.1.8): 100% of 94 tests passed.
  - `imce.build.layering.fixture_fails.symlinked_artifact` and `.aliased_library` both pass.
- **Latest commit.**
  - `_imce_unaliased` now covers link libraries and linked sources wherever they lie, with the build-root prefix tolerated.
  - The ALIASED_LIBRARY fixture fails with its stated diagnostic.
  - The review-29 direction (the link on the accepted artifact's own path) is closed.
- **No false failures from the new check.**
  - A fixture copy built under a build root reached through a symbolic link passes with IMCE_FIXTURE_UPWARD=SHARED_OUTPUT_DIRECTORY.
  - A foundation helper that is a versioned SHARED library (VERSION 1.2.3, SOVERSION 1, a two-step name-link chain) under a symlinked build root, with clang++-21, passes 5/5.
- **A2.** Apart from finding 1, the target-graph check and its listed limitations leave A2 meaningfully satisfied. Finding 1 is a hole in the checked link-library route, so A2 is not met as stated.
- **A3 and A4.** The format, SPDX, tidy, -Werror, werror-control and vendored tests pass in both A1 runs. `werror-control-32.txt` shows the fixture failing to detect warnings with IMCE_WARNINGS_AS_ERRORS=OFF (ctest exit 8), as designed. NOTICE attributes asc-cmake.
- **Evidence.**
  - The round-32 logs show GNU 15.2.0 and Clang 21.1.8 at 94/94 (debug and release), and CMake 3.25.2 at 66/66.
  - Those logs include the two new fixture tests, and the pass counts match my runs.
  - The records name commit f6da78d but are bound by content hash: `tools/imce-os claim stale` reports 0 of 7 claims stale.
  - As instructed, I did not count EVD-BUILD-CI-24 covering an earlier commit.

VERDICT: return
