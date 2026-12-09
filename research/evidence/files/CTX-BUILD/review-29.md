SUBJECT: 148d0cf323c52459d7275b00176298b2d5b637cecbecac61ea7f511188b4788f

Reviewer: claude-reviewer (a fresh agent given only the brief, the diff and AGENTS.md; it wrote none of the node). Local paths are shortened to <repo> and <scratch>.

I reviewed committed HEAD f6da78d. HEAD did not change while I worked. The only working-tree change was .claude/settings.json, which I ignored as instructed. I changed nothing in the repository. All builds ran under <scratch>/reviewer21/ (written S below; R = <repo>).

## Findings

### 1. A link library that is an allowed helper's artifact can be made the same file as a kernels target's object file. The check passes and the foundation link probe contains kernels code. (Reproduced)

**What the claim promises.** The claim and build.json say link libraries are limited to "artifacts … of a target in the layer's dependency closure or of a lower layer". The new commit's stated principle is that an accepted artifact is taken "only by its own path … so no symbolic link can make it stand for another file".

**What the code does.** That symbolic-link guard exists only in the linked-source branch (`ImceCheckLayering.cmake` ~805-815), and only for paths inside the build tree. `_imce_library_allowed` takes any token in `_artifacts` whose owner is in the closure. It never compares the artifact's real path with its written path, and never checks whether the real path lies in a higher layer's directories.

**How the evasion works.**
- A foundation module creates, at configure time, a symbolic link `<build>/alias` pointing to the object directory of a kernels module target.
- It points a foundation helper's ARCHIVE_OUTPUT_DIRECTORY at that link and names the helper's archive `k.cc.o`.
- The helper's listed artifact `<build>/alias/k.cc.o` is now the same file as the kernels target's compiled object.
- Foundation links the helper with an ordinary `target_link_libraries`.
- No listed limitation covers this. The link is made by a CMake command at configure time, not by a custom command, build step, launcher, rule variable or configure_file. The route used, link libraries limited to closure artifacts, is one the claim says is checked.

**Reproduction (copy of the fixture project).**
```
cp -r $R/cmake/fixtures/project $S/t6 && cd $S/t6 && mkdir -p kernels/evil foundation/sneak
printf '# SPDX-License-Identifier: Apache-2.0\nadd_library(fixture_kevil STATIC "${CMAKE_CURRENT_SOURCE_DIR}/k.cc")\nadd_dependencies(fixture_kevil fixture_fh)\n' > kernels/evil/CMakeLists.txt
printf '// SPDX-License-Identifier: Apache-2.0\nint KernelsEvilSecret() { return 42; }\n' > kernels/evil/k.cc
printf '// SPDX-License-Identifier: Apache-2.0\nint FoundationHelper() { return 1; }\n' > foundation/sneak/h.cc
cat > foundation/sneak/CMakeLists.txt <<'EOF2'
# SPDX-License-Identifier: Apache-2.0
set(_alias "${CMAKE_BINARY_DIR}/alias")
file(MAKE_DIRECTORY "${CMAKE_BINARY_DIR}/kernels/evil/CMakeFiles/fixture_kevil.dir")
if(NOT IS_SYMLINK "${_alias}")
  file(CREATE_LINK "${CMAKE_BINARY_DIR}/kernels/evil/CMakeFiles/fixture_kevil.dir" "${_alias}" SYMBOLIC)
endif()
add_library(fixture_fh STATIC "${CMAKE_CURRENT_SOURCE_DIR}/h.cc")
set_target_properties(fixture_fh PROPERTIES ARCHIVE_OUTPUT_DIRECTORY "${_alias}"
  PREFIX "" OUTPUT_NAME "k.cc" SUFFIX ".o")
target_link_libraries(imce_foundation PUBLIC fixture_fh)
EOF2
cmake -S $S/t6 -B $S/t6b -G Ninja -DIMCE_CMAKE_DIR=$R/cmake -DCMAKE_CXX_COMPILER=g++-15
cmake --build $S/t6b                       # exit 0
touch kernels/evil/k.cc; cmake --build $S/t6b; cmake --build $S/t6b   # ordinary incremental build
ctest --test-dir $S/t6b
nm -C $S/t6b/imce_foundation_link | grep -i evil
readlink -f $S/t6b/alias/k.cc.o
```

**Observed.**
- `imce.build.layering ... Passed` and `100% tests passed out of 5`.
- `nm`: `T KernelsEvilSecret()` inside `imce_foundation_link`, the foundation link probe.
- `readlink -f`: `.../t6b/kernels/evil/CMakeFiles/fixture_kevil.dir/k.cc.o`, which is inside kernels' own build directory, a directory the claim says kernels owns.

**The same aliasing reaches the source route the commit closed.** If the link sits outside the build tree (`${CMAKE_BINARY_DIR}/../alias`) and the kernels target's binary directory is outside kernels' roots (`add_subdirectory(impl "${CMAKE_BINARY_DIR}/elsewhere/kevil")`), foundation can also name the helper's artifact as an EXTERNAL_OBJECT source.
- The check passes.
- After `touch k.cc` and a rebuild, `nm -A foundation/libimce_foundation.a` shows `k.cc.o: T _Z17KernelsEvilSecretv` (S/t2, S/t2b).
- The source check refuses only symbolic links inside the build tree, so this is consistent with the claim's literal wording. It still contradicts the commit's stated principle that no link can make an accepted artifact stand for another file.

**Suggested fix (untested).** For every accepted artifact path, whether a link library or a linked source:
- require its real path to equal its written path (below the build-root prefix), wherever it lies; or
- require its real path to lie in no higher layer's directories and to be no other target's output.

Add a fixture for each route.

## What I verified

- **A1.** `CXX=<c> cmake --preset cpu-debug -B S/a1-<c>`, then build and ctest:
  - g++-15 (GNU 15.2.0): 100% of 93 tests passed.
  - clang++-21 (Clang 21.1.8): 100% of 93 tests passed.
- **Latest commit.**
  - The object-directory inference is removed as described.
  - The OBJECT_SOURCE, STATIC_/LOOSE_OBJECT_SOURCE, SPOOFED_/NESTED_/REVERSE_NESTED_/LINKED_OBJECT_DIRECTORY and SYMLINKED_ARTIFACT expect tests pass with their stated diagnostics.
  - Review 28's SHORT-strategy reproduction, re-run against HEAD, now fails with "no artifact the codemodel lists" and "reached through a symbolic link inside the build tree".
- **A2.** Apart from finding 1, the target-graph check and its listed limitations leave A2 meaningfully satisfied. Finding 1 is a hole in the checked link-library route, which the claim says is limited to closure artifacts. So A2 is not met as stated.
- **A3.** The format, SPDX, tidy and -Werror fixtures and the werror control pass under both compilers. werror-control-31.txt shows the fixture test failing with IMCE_WARNINGS_AS_ERRORS=OFF, as designed.
- **A4.** imce.build.vendored passes, and NOTICE attributes asc-cmake.
- **Evidence.**
  - The round-31 logs show GNU 15.2.0 and Clang 21.1.8 at 93/93 (debug and release), and CMake 3.25.2 at 65/65, which matches my runs.
  - The records name ac2b196 but are bound by content hash: `tools/imce-os claim stale` reports 0 of 7 claims stale.
  - As instructed, I did not count EVD-BUILD-CI-24 covering an earlier commit.

VERDICT: return
