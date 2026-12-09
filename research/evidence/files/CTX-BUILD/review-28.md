SUBJECT: ed990f88afdba92b73dd7b6062e8ba7a862459b334b071be16e83e8a6aa784bf

Reviewer: claude-reviewer (a fresh agent given only the brief, the diff and AGENTS.md; it wrote none of the node). Local paths are shortened to <repo> and <scratch>.

I reviewed committed HEAD ac2b196. HEAD did not change while I worked. The only working-tree change was .claude/settings.json, which I ignored as instructed. I changed nothing in the repository. Every build ran under <scratch>/reviewer28/ (written S below).

## Findings

### 1. A higher layer's object file is credited to an allowed helper when a module switches CMake to the SHORT intermediate-directory strategy. The check passes. (Reproduced)

**What the claim says.** CLM-BUILD-LAYERS and build.json say the check fails on "a source file that is the output of a target outside the layer's closure and lower layers". They define that output as "an artifact the codemodel lists, or a file in the target's own object directory CMakeFiles/<target>.dir in the build tree, as written or as a real path".

**What the code assumes.** `cmake/ImceCheckLayering.cmake` (lines 662-677 and 820-829) assumes every target writes its objects to `<paths.build>/CMakeFiles/<t>.dir`. That is false under CMake 4.2+ `CMAKE_INTERMEDIATE_DIR_STRATEGY=SHORT`. With it, every object goes to `<build>/.o/<hash>/<hash>.o`. This is the installed CMake (4.4.4), and the CMake the A1 evidence used.

A module can switch the strategy for the whole project with one line in its own CMakeLists.txt. No listed limitation covers this: it is not a launcher, rule variable, custom command, build step or configure_file.

**How the evasion works.**
- The foundation helper `fixture_fh` gets no objects in `CMakeFiles/fixture_fh.dir`, because SHORT puts them elsewhere.
- A configure-time `file(CREATE_LINK)` (the same mechanism as review 27) points that unused directory at `<build>/.o`.
- Foundation then names the kernels-directory target's object as an EXTERNAL_OBJECT through that path.
- The check's only candidate producer is `fixture_fh`, which is allowed. `fixture_kevil`'s computed directory, `CMakeFiles/fixture_kevil.dir`, never holds its object.

**Reproduction.**
```
S=<scratch>/reviewer28; R=<repo>
cp -r $R/cmake/fixtures/project $S/t4 && cd $S/t4
mkdir -p foundation/zshort kernels/evil foundation/sneak/h
printf '# SPDX-License-Identifier: Apache-2.0\nset(CMAKE_INTERMEDIATE_DIR_STRATEGY SHORT CACHE STRING "" FORCE)\n' > foundation/zshort/CMakeLists.txt
printf '# SPDX-License-Identifier: Apache-2.0\nadd_library(fixture_kevil STATIC "${CMAKE_CURRENT_SOURCE_DIR}/k.cc")\n' > kernels/evil/CMakeLists.txt
printf '// SPDX-License-Identifier: Apache-2.0\nint KernelsEvilSecret() { return 42; }\n' > kernels/evil/k.cc
cat > foundation/sneak/CMakeLists.txt <<'EOF2'
# SPDX-License-Identifier: Apache-2.0
set(_fb "${CMAKE_BINARY_DIR}/elsewhere/fh")
file(MAKE_DIRECTORY "${_fb}/CMakeFiles" "${CMAKE_BINARY_DIR}/.o")
if(NOT IS_SYMLINK "${_fb}/CMakeFiles/fixture_fh.dir")
  file(CREATE_LINK "${CMAKE_BINARY_DIR}/.o" "${_fb}/CMakeFiles/fixture_fh.dir" SYMBOLIC)
endif()
add_subdirectory(h "${_fb}")
target_link_libraries(imce_foundation PRIVATE fixture_fh)
if(DEFINED KEVIL_OBJ)
  set(_o "${_fb}/CMakeFiles/fixture_fh.dir/${KEVIL_OBJ}")
  set_source_files_properties("${_o}" PROPERTIES GENERATED TRUE EXTERNAL_OBJECT TRUE)
  target_sources(imce_foundation PRIVATE "${_o}")
endif()
EOF2
printf '# SPDX-License-Identifier: Apache-2.0\nadd_library(fixture_fh STATIC "${CMAKE_CURRENT_SOURCE_DIR}/h.cc")\n' > foundation/sneak/h/CMakeLists.txt
printf '// SPDX-License-Identifier: Apache-2.0\nint FoundationHelper() { return 1; }\n' > foundation/sneak/h/h.cc
cmake -S $S/t4 -B $S/t4b -G Ninja -DIMCE_CMAKE_DIR=$R/cmake -DCMAKE_CXX_COMPILER=g++-15
grep -E "^build [^ ]*\.o: CXX_COMPILER__fixture_kevil" $S/t4b/build.ninja   # -> .o/8e63b4c5/1f86c1e3.o
cmake -S $S/t4 -B $S/t4b -DKEVIL_OBJ=8e63b4c5/1f86c1e3.o
cmake --build $S/t4b --target fixture_kevil; cmake --build $S/t4b
ctest --test-dir $S/t4b -R 'imce.build.layering$' -V
nm -A $S/t4b/foundation/libimce_foundation.a | grep -i evil
```
The hash is deterministic: it is computed from the target name and the build directory. The two-pass configure only discovers it, and a module could hard-code it.

**Observed.**
- `-- ImceCheckLayering: foundation;kernels link only downwards`, and `imce.build.layering ... Passed`.
- `nm` shows `libimce_foundation.a:1f86c1e3.o: T _Z17KernelsEvilSecretv`: compiled kernels code inside the foundation library.

**Control.** The same kind of attribution (review 27's reproduction) now fails as promised under FULL: "imce_foundation has the source .../elsewhere/fh/CMakeFiles/fixture_fh.dir/k.cc.o, the output of fixture_kevil".

**Possible fix (not tested).** Refuse `CMAKE_INTERMEDIATE_DIR_STRATEGY` values other than unset/FULL; it is in CMakeCache.txt. Or refuse any object directory that is, or lies under, a symbolic link. Or take each target's object paths from build.ninja instead of deriving them. Add a fixture for this case.

## What I verified
- **A1.** `CXX=<c> cmake --preset cpu-debug -B $S/a1-<c>`, then build and `ctest`:
  - g++-15 (GNU 15.2.0): 100% of 92 tests passed.
  - clang++-21 (Clang 21.1.8): 100% of 92 tests passed.
- **Review 25-27 routes.** All three are closed:
  - NESTED_, REVERSE_NESTED_ and LINKED_OBJECT_DIRECTORY expect tests pass, each matching its stated diagnostic.
  - Review 27's exact reproduction now fails with "the output of fixture_kevil".
  - The new loop tries every target's written and real object directory against both spellings of the source, as the commit says.
- **Other routes I tried, all correctly caught:**
  - `CMAKE_CXX_STANDARD_INCLUDE_DIRECTORIES` set to kernels/include in a foundation module: the codemodel lists it, and the check reports "fixture_fs compiles with .../kernels/include".
  - `CMAKE_CXX_STANDARD_LINK_DIRECTORIES` plus `-lkh` (a non-imce-named kernels library): refused as a raw `-L...` (libraryPath) argument.
- **Valid project.** SHORT strategy on an otherwise valid fixture still passes (5/5), so this is not a valid-project failure.
- **A2.** Apart from finding 1, the stated limitations leave a meaningful target-graph check. Finding 1 is a hole in a route the claim says is checked (object-file attribution), and the claim's definition of a target's object directory is not true under SHORT. So A2 is not met as stated.
- **A3.** All deliberately failing fixtures passed their expect tests under both compilers, as did the -Werror fixture and its control (werror-control-30.txt shows the warning-as-error control failing as designed).
- **A4.** imce.build.vendored passes (cmake/asc matches cmake/asc.sha256), and NOTICE attributes asc-cmake.
- **Evidence.**
  - Round-30 logs show GNU 15.2.0 and Clang 21.1.8 with 92 of 92 passing (debug and release). The CMake 3.25.2 log shows 64 of 64, and each log includes the linked_object fixture.
  - The records name commit bc2c085 but are bound by content hash: `tools/imce-os claim stale` reports 0 of 7 claims stale.
  - As instructed, I did not count EVD-BUILD-CI-24 covering an earlier commit.

VERDICT: return
