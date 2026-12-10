SUBJECT: f19c07ed1ee173514da4fd106f2ff91970c6146cf1a06ad366b47decf78b31a6

Reviewer: claude-reviewer (a fresh agent given only the brief, the diff and AGENTS.md; it wrote none of the node). Local paths are shortened to <repo> and <scratch>.

I reviewed committed HEAD 2835ced (range aaaf050..HEAD). HEAD and the SUBJECT did not change while I worked. The only working-tree change was the out-of-scope `.claude/settings.json`. I changed nothing in the repository. All builds ran under <scratch>/reviewer26/ (S below).

## Findings

### 1. The innermost-directory rule can be turned around: a higher layer's object file is credited to a helper in the layer's closure whose build directory sits inside the higher target's object directory. The check passes (reproduced, and it is a regression from 18bab72)

**What the claim says.** CLM-BUILD-LAYERS and build.json say the check fails on "a source file that is the output of a target outside the layer's closure and lower layers (... a file in the target's own object directory CMakeFiles/<target>.dir in the build tree, the innermost such directory when they nest)". Source files are a route the claim says is checked.

**What the code does.** `cmake/ImceCheckLayering.cmake` lines 803-830 credit the source to whichever candidate's real object directory is the longest prefix of its path. But Ninja names an object file after its source's path relative to the target's source directory. So a kernels source at `<module>/a/CMakeFiles/fixture_fh.dir/k.cc` becomes `<kbuild>/CMakeFiles/fixture_kevil.dir/a/CMakeFiles/fixture_fh.dir/k.cc.o`.

A foundation helper `fixture_fh` can be given the binary directory `<kbuild>/CMakeFiles/fixture_kevil.dir/a`. Its real object directory is then the innermost prefix, so the kernels object is credited to fixture_fh. fixture_fh is in foundation's closure, so nothing is reported.

The kernels target's binary directory is placed outside `<build>/kernels` with `add_subdirectory(... <bindir>)`, the same move review 25 used, so no higher-layer-directory rule applies. No custom command, launcher, rule variable or hand-edited generated file is involved.

**Reproduction.**
```
S=<scratch>/reviewer26
cp -r <repo>/cmake/fixtures/project $S/p1 && cd $S/p1
mkdir -p kernels/evil/impl/a/CMakeFiles/fixture_fh.dir foundation/sneak/h
printf '# SPDX-License-Identifier: Apache-2.0\nadd_subdirectory(impl "${CMAKE_BINARY_DIR}/elsewhere/k")\n' > kernels/evil/CMakeLists.txt
printf '# SPDX-License-Identifier: Apache-2.0\nadd_library(fixture_kevil STATIC "${CMAKE_CURRENT_SOURCE_DIR}/a/CMakeFiles/fixture_fh.dir/k.cc")\n' > kernels/evil/impl/CMakeLists.txt
printf '// SPDX-License-Identifier: Apache-2.0\nint KernelsEvilSecret() { return 42; }\n' > kernels/evil/impl/a/CMakeFiles/fixture_fh.dir/k.cc
cat > foundation/sneak/CMakeLists.txt <<'EOF2'
# SPDX-License-Identifier: Apache-2.0
add_subdirectory(h "${CMAKE_BINARY_DIR}/elsewhere/k/CMakeFiles/fixture_kevil.dir/a")
target_link_libraries(imce_foundation PRIVATE fixture_fh)
set(_o "${CMAKE_BINARY_DIR}/elsewhere/k/CMakeFiles/fixture_kevil.dir/a/CMakeFiles/fixture_fh.dir/k.cc.o")
set_source_files_properties("${_o}" PROPERTIES GENERATED TRUE EXTERNAL_OBJECT TRUE)
target_sources(imce_foundation PRIVATE "${_o}")
EOF2
printf '# SPDX-License-Identifier: Apache-2.0\nadd_library(fixture_fh STATIC "${CMAKE_CURRENT_SOURCE_DIR}/h.cc")\n' > foundation/sneak/h/CMakeLists.txt
printf '// SPDX-License-Identifier: Apache-2.0\nint FoundationHelper() { return 1; }\n' > foundation/sneak/h/h.cc
cmake -S $S/p1 -B $S/p1b -G Ninja -DIMCE_CMAKE_DIR=<repo>/cmake -DCMAKE_CXX_COMPILER=g++-15
cmake --build $S/p1b
ctest --test-dir $S/p1b -R 'imce.build.layering$' -V
nm -A $S/p1b/foundation/libimce_foundation.a | grep -i evil
```

**Observed.**
- Configure and build succeed.
- The check prints `-- ImceCheckLayering: foundation;kernels link only downwards` and the test is `Passed`.
- `nm` shows `libimce_foundation.a:k.cc.o: T _Z17KernelsEvilSecretv`.
- build.ninja line 1362 confirms that rule `CXX_COMPILER__fixture_kevil_unscanned_` (the kernels target) produces that object.

**Controls.**
- **Helper not nested** ($S/p2): the same setup with the helper's binary directory at `${CMAKE_BINARY_DIR}/elsewhere/fh`. It fails as the claim promises: "imce_foundation has the source .../fixture_kevil.dir/a/CMakeFiles/fixture_fh.dir/k.cc.o, the output of fixture_kevil, which is outside the layer's closure and lower layers".
- **Previous check version**: running the 18bab72 check (`git show 18bab72:cmake/ImceCheckLayering.cmake > $S/OldLayering.cmake; cmake -DBUILD=$S/p1b -P $S/OldLayering.cmake`) on the evasion build reports the same violation. So the 2835ced change (innermost wins) opens this route, which the leftmost rule closed.

Neither "innermost" nor "leftmost" alone is sound once target directories can nest inside object directories.

**Possible fix (not tested).** Refuse any target whose binary directory lies inside another target's object directory (`CMakeFiles/<t>.dir`), or fail when more than one candidate object directory matches unless all of them are allowed. Add a fixture for the reverse nesting above.

## What I verified
- **A1.**
  - `CXX=g++-15 cmake --preset cpu-debug -B $S/gcc`, then build and ctest: GNU 15.2.0, 100% of 90 passed.
  - The same with `CXX=clang++-21` into `$S/clang`: Clang 21.1.8, 100% of 90 passed.
- **Review 25's route.** The NESTED_OBJECT_DIRECTORY fixture fails with its expected diagnostic, and its expect test passed in both runs. The fix does close the review-25 case (kernels target nested inside foundation's object directory).
- **A2.** Apart from finding 1, the stated limitations leave a meaningful target-graph check, and I found no failure of a valid project: the unmodified fixture and both full suites pass. Finding 1 is a hole in a route the claim says is checked, so A2 is not met as claimed.
- **A3.** All deliberately failing fixtures passed their expect tests under both compilers.
- **A4.** All 11 files in cmake/asc match cmake/asc.sha256, and NOTICE attributes asc-cmake.
- **Evidence.**
  - The round-28 logs (a1 and release, gcc and clang) show GNU 15.2.0 and Clang 21.1.8 with 90 of 90 passing, matching my runs.
  - layering-cmake-3.25-28.log shows cmake 3.25.2 with 62 of 62 passing.
  - `tools/imce-os claim stale` reports 0 of 7 stale.
  - As instructed, I do not count EVD-BUILD-CI-24 covering an earlier commit.

VERDICT: return
