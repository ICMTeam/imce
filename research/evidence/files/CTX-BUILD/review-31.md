SUBJECT: 5aaff5c6a2976ea1a4981a61b11977e9b097a59937fe132407eb635d7638497d

Reviewer: claude-reviewer (a fresh agent given only the brief, the diff and AGENTS.md; it wrote none of the node). Local paths are shortened to <repo> and <scratch>.

I reviewed committed HEAD 721d216. HEAD did not change while I worked. The only working-tree change was `.claude/settings.json`, which I ignored. I changed nothing in the repository. All builds ran under <scratch>/reviewer23/ (S below; R = <repo>).

## Findings

### 1. A fake `CMakeCache.txt` in this project's own build directory hides a symbolic link from the new check. A kernels object file then overwrites a foundation helper's artifact, and the check passes. (Reproduced)

**What the check does.** The new rule 3 searches the build tree for symbolic links. It runs `find <build> -mindepth 1 ( -type d -exec test -e {}/CMakeCache.txt ; -prune ) -o -type l -print` (cmake/ImceCheckLayering.cmake, about line 769). It skips any directory that merely contains a file named `CMakeCache.txt`.

**Why that is not enough.**
- Any `CMakeLists.txt` can create such a file at configure time with `file(WRITE)`.
- It can do so in its own binary directory, which is the build directory of this project's targets.
- The claim excludes only "build trees of other CMake projects inside it". The skipped directory here holds a target of this project, as the codemodel records.
- Rule 2 checks only artifacts. The object files of a STATIC library are not artifacts, so a symbolic link on the object directory is caught only by rule 3.
- Rule 1 checks only that the build directory lies lexically inside the build tree.
- Result: a kernels target that is in no closure compiles its object through a symlinked `CMakeFiles/<t>.dir`. The object lands on the plain path of foundation's helper artifact, and the claim's statement "the build tree may hold no symbolic link except CMake's version links" is not true.
- The route used, a link library of `imce_foundation`, is one the claim says is checked. `file(WRITE)` and `file(CREATE_LINK)` at configure time are not among the listed limitations.

**Reproduction** (this is review 30's setup, with the link moved from the artifact path to the object directory):
```
S=<scratch>/reviewer23; R=<repo>
cp -r $R/cmake/fixtures/project $S/e1 && cd $S/e1 && mkdir -p kernels/evil foundation/sneak
printf '// SPDX-License-Identifier: Apache-2.0\nint KernelsEvilSecret() { return 42; }\n' > kernels/evil/k.cc
cat > kernels/evil/CMakeLists.txt <<'EOF2'
# SPDX-License-Identifier: Apache-2.0
file(MAKE_DIRECTORY "${CMAKE_BINARY_DIR}/foundation/sneak")
file(MAKE_DIRECTORY "${CMAKE_CURRENT_BINARY_DIR}/CMakeFiles")
file(WRITE "${CMAKE_CURRENT_BINARY_DIR}/CMakeCache.txt" "")
set(_od "${CMAKE_CURRENT_BINARY_DIR}/CMakeFiles/fixture_kevil.dir")
if(NOT IS_SYMLINK "${_od}")
  file(CREATE_LINK "${CMAKE_BINARY_DIR}/foundation/sneak" "${_od}" SYMBOLIC)
endif()
add_library(fixture_kevil STATIC "${CMAKE_CURRENT_SOURCE_DIR}/k.cc")
add_dependencies(fixture_kevil fixture_fh)
EOF2
printf '// SPDX-License-Identifier: Apache-2.0\nint FoundationHelper() { return 1; }\n' > foundation/sneak/h.cc
cat > foundation/sneak/CMakeLists.txt <<'EOF2'
# SPDX-License-Identifier: Apache-2.0
add_library(fixture_fh STATIC "${CMAKE_CURRENT_SOURCE_DIR}/h.cc")
set_target_properties(fixture_fh PROPERTIES PREFIX "" OUTPUT_NAME "k.cc" SUFFIX ".o")
target_link_libraries(imce_foundation PUBLIC "$<LINK_LIBRARY:WHOLE_ARCHIVE,fixture_fh>")
EOF2
cmake -S $S/e1 -B $S/e1b -G Ninja -DIMCE_CMAKE_DIR=$R/cmake -DCMAKE_CXX_COMPILER=g++-15
cmake --build $S/e1b
touch kernels/evil/k.cc; cmake --build $S/e1b; cmake --build $S/e1b
ctest --test-dir $S/e1b -R imce.build.layering
nm -C $S/e1b/imce_foundation_link | grep -i evil
```

**Observed.**
- Incremental build: `[1/3] Building CXX object kernels/evil/CMakeFiles/fixture_kevil.dir/k.cc.o`. Through the link, that object is `foundation/sneak/k.cc.o`, the artifact of `fixture_fh`.
- `imce.build.layering ... Passed`, `100% tests passed out of 1`. The full ctest also passed.
- `nm`: `0000000000001138 T KernelsEvilSecret()` inside the foundation link probe `imce_foundation_link`.
- `ls -la e1b/kernels/evil/CMakeFiles/` shows `fixture_kevil.dir -> .../e1b/foundation/sneak`.

**Control.** The same tree without the `file(WRITE ... CMakeCache.txt)` line fails as intended: "The build tree has a symbolic link, which may make one file stand for another". So the fake cache file alone defeats the new rule.

**Suggested fix (untested).**
- Do not skip a directory that is, or contains, the build directory of any codemodel target.
- Better still: refuse, without exception, any `CMakeCache.txt` below the build root other than in a directory that no target of this project's codemodel lies in or under.
- Add a fixture for this case.

## What I verified

- **A1.**
  - I ran `CXX=<c> cmake --preset cpu-debug -B S/a1-<c>`, then `cmake --build` and `ctest`.
  - g++-15 (GNU 15.2.0): 100% of 95 tests passed.
  - clang++-21 (Clang 21.1.8): 100% of 95 tests passed.
  - Both runs include `imce.build.layering.fixture_fails.reversed_alias`.
- **Latest commit.**
  - Rules 1 and 2 are applied to every codemodel target.
  - The REVERSED_ALIAS fixture fails with its stated diagnostic: "Target fixture_kwriter writes its artifact through a symbolic link", matching the test regex.
  - Review 30's exact setup (the link on the artifact path) is now caught.
  - Without the fake cache file, rule 3 catches the object-directory link too.
  - I found no false failure for normal in-tree builds: both presets pass.
- **A2.** Apart from finding 1, the target-graph check and its listed limitations leave A2 meaningfully satisfied. Finding 1 opens a checked route (link libraries), and the claim and build.json state more than the check enforces. So A2 is not met as stated.
- **A3.** The format, SPDX, tidy, -Werror and werror-control tests pass in both runs. `werror-control-33.txt` shows the fixture detecting disabled -Werror (ctest exit 8, as designed).
- **A4.** cmake/asc matches `cmake/asc.sha256` (sha256sum -c is all OK). NOTICE attributes asc-cmake.
- **Evidence.**
  - The round-33 logs show GNU 15.2.0 and Clang 21.1.8 at 95/95 (debug and release), and CMake 3.25.2 at 67/67. All include `reversed_alias`, and the counts match my runs.
  - `tools/imce-os claim stale`: 0 stale of 7.
  - As instructed, I did not count EVD-BUILD-CI-24 covering an earlier commit.

VERDICT: return
