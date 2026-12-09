SUBJECT: 9baf1c8d4a628d1867d6ef513f43f5276755f1b13d0675226d5c031339fae04b

Reviewer: claude-reviewer (a fresh agent given only the brief, the diff and AGENTS.md; it wrote none of the node). Local paths are shortened to <repo> and <scratch>.

I reviewed committed HEAD 18bab72 (range aaaf050..HEAD). HEAD and the SUBJECT did not change while I worked. The only working-tree change was the out-of-scope `.claude/settings.json`. I changed nothing in the repository: all builds ran under <scratch>/reviewer17/.

## Findings

### 1. The object-directory credit uses only the leftmost `CMakeFiles/<t>.dir/` in a path. A higher layer's object file built inside an allowed target's object directory is credited to the allowed target, and the check passes (reproduced)

**What the claim says.** CLM-BUILD-LAYERS and build.json say the check fails on "a source file that is the output of a target outside the layer's closure and lower layers (an artifact the codemodel lists, or a file in the target's own object directory CMakeFiles/<target>.dir in the build tree)". Source files are a route the claim says is checked.

**What the code does.** `cmake/ImceCheckLayering.cmake` lines 799-821:
- `_spelling MATCHES "/CMakeFiles/([^/]+)\\.dir/"` captures only the leftmost object-directory component.
- When that candidate's real object directory is a prefix of the path, the source is credited to that candidate. No deeper `CMakeFiles/<t>.dir/` is ever looked at.
- So a kernels target whose binary directory lies inside foundation's own object directory produces object files whose paths start with `<build>/foundation/CMakeFiles/imce_foundation.dir/`. Those files are credited to imce_foundation, which is in foundation's closure.
- The directory is not one kernels owns (kernels' roots are its source root, `<build>/kernels` and its umbrella), so the higher-layer-directory test does not catch it either.

This needs no custom command, launcher, rule variable, configure_file or hand-edited generated file. It uses only `add_subdirectory` with an explicit binary directory in a kernels module, and `target_sources` in a foundation module.

**Reproduction.** S=<scratch>/reviewer17
```
cp -r <repo>/cmake/fixtures/project $S/p1 && cd $S/p1
mkdir -p kernels/evil/impl
printf '# SPDX-License-Identifier: Apache-2.0\nadd_subdirectory(impl "${CMAKE_BINARY_DIR}/foundation/CMakeFiles/imce_foundation.dir/k")\n' > kernels/evil/CMakeLists.txt
printf '# SPDX-License-Identifier: Apache-2.0\nadd_library(fixture_kevil STATIC "${CMAKE_CURRENT_SOURCE_DIR}/k.cc")\n' > kernels/evil/impl/CMakeLists.txt
printf '// SPDX-License-Identifier: Apache-2.0\nint KernelsEvilSecret() { return 42; }\n' > kernels/evil/impl/k.cc
cat >> foundation/probe/CMakeLists.txt <<'EOF2'
set(_o "${CMAKE_BINARY_DIR}/foundation/CMakeFiles/imce_foundation.dir/k/CMakeFiles/fixture_kevil.dir/k.cc.o")
set_source_files_properties("${_o}" PROPERTIES GENERATED TRUE EXTERNAL_OBJECT TRUE)
target_sources(imce_foundation PRIVATE "${_o}")
EOF2
cmake -S $S/p1 -B $S/p1b -G Ninja -DIMCE_CMAKE_DIR=<repo>/cmake -DCMAKE_CXX_COMPILER=g++-15
cmake --build $S/p1b
ctest --test-dir $S/p1b -R imce.build.layering -V
nm -A $S/p1b/foundation/libimce_foundation.a | grep Evil
```

**Observed.**
- Configure and build succeed. Ninja builds the kernels object through its own rule, so no ordering trick is needed.
- The check prints `-- ImceCheckLayering: foundation;kernels link only downwards` and `imce.build.layering ... Passed`.
- `nm` shows `libimce_foundation.a:k.cc.o: T _Z17KernelsEvilSecretv`: foundation's archive contains an object compiled by kernels target fixture_kevil from kernels/ sources.
- The same evasion also passes with CMake 3.25.2 (`$S/p1c`).

**Control** ($S/p2). This is the identical setup with the kernels binary directory at `${CMAKE_BINARY_DIR}/elsewhere/k`, so it is not nested. It is refused as the claim promises: "Layer foundation: imce_foundation has the source .../elsewhere/k/CMakeFiles/fixture_kevil.dir/k.cc.o, the output of fixture_kevil, which is outside the layer's closure and lower layers".

So the nesting alone defeats the rule. The object file is in fixture_kevil's own object directory in the build tree, exactly the case the claim says fails.

**Possible fix (not tested).** Credit the source to the target whose real object directory is the longest prefix of the path, or test every `/CMakeFiles/<t>.dir/` occurrence and take the innermost match. Alternatively, refuse a target whose binary directory lies inside another target's object directory. Add a fixture with a nested binary directory.

### Other observations (not defects)
- A file a foundation module writes at configure time (`file(WRITE)`) into its own real object directory with a `.o` name is credited to that target. By the claim's own definition ("a file in the target's own object directory") it counts as that target's output. Its upward reach would be a linker script, which is equivalent to the non-object-named linked source the claim already lists as uninspected. I do not count it.
- The SPOOFED_OBJECT_DIRECTORY fixture comment says "in the source tree", but the file is under `${CMAKE_CURRENT_BINARY_DIR}/spoof/...`. It is still a look-alike outside the real object directory and is refused with the stated diagnostic. This is wording only.

## What I verified
- **A1.**
  - `CXX=g++-15 cmake --preset cpu-debug -B $S/gcc`, then build and ctest: 100% of 89 passed, GNU 15.2.0.
  - The same with `CXX=clang++-21` into `$S/clang`: 100% of 89 passed, Clang 21.1.8.
- **CMake 3.25.**
  - The fix in 18bab72 replaces the `/?$` pattern, which can match the empty string, with `/+$` plus APPEND.
  - With CMake 3.25.2 (`CXX=g++-15`, preset cpu-debug into `$S/m325`), all 61 `imce.build.layering*` tests pass, including `fixture_fails.spoofed_object_directory`. This confirms both that a58b57c failed there (the EVD-BUILD-CMAKE325-26 record, verdict fail) and that 18bab72 fixes it.
- **Review 24's route.** The SPOOFED_OBJECT_DIRECTORY fixture fails with the expected "an object file or library no target produces" diagnostic, under both compilers and under 3.25.
- **A2.** Apart from finding 1, the stated limitations still leave a meaningful target-graph check. The unmodified fixture and the full suites pass, so I found no failure of a valid project.
- **A3.** The deliberately failing fixtures pass their expect tests in all runs.
- **A4.** All 11 files in `cmake/asc` match `cmake/asc.sha256`. NOTICE attributes asc-cmake.
- **Evidence.**
  - The round-27 logs (a1 and release, gcc and clang) show 100% of 89 passed, the same as my runs.
  - layering-cmake-3.25-27.log shows cmake 3.25.2 with 61 of 61 passing.
  - `tools/imce-os claim stale` reports 0 of 7 stale.
  - As instructed, I do not count EVD-BUILD-CI-24 covering an earlier commit.

VERDICT: return
