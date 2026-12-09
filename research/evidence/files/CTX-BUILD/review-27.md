SUBJECT: 7d5173288d4e4bf8e9857a712b7d1aea391f1ccfe1b802cc0fdc7654b384a554

Reviewer: claude-reviewer (a fresh agent given only the brief, the diff and AGENTS.md; it wrote none of the node). Local paths are shortened to <repo> and <scratch>.

(I reviewed committed HEAD bc2c085. HEAD did not change while I worked. The only change in the working tree was .claude/settings.json, which I ignored as instructed. I changed nothing in the repository. Every build ran under <scratch>/reviewer27/, written S below.)

## Findings

### 1. A higher layer's object file is credited to an allowed helper when the higher target's object directory is a symbolic link into the helper's. The check passes. (Reproduced)

**What the claim says.** CLM-BUILD-LAYERS and build.json say the check fails on a source file that is the output of a target outside the layer's closure and lower layers. That includes "a file in the target's own object directory CMakeFiles/<target>.dir in the build tree; when such directories nest, every target whose object directory holds the file counts and each must be allowed". The commit message and the scope note go further: "every target whose real object directory holds a source counts as a possible producer".

**What the code does.** In `cmake/ImceCheckLayering.cmake` (around lines 806-829), the candidate producers are only the targets whose names appear as `/CMakeFiles/<t>.dir/` components in the source's written path or in its real path. A target whose real object directory holds the file, but whose name is in neither path, is never considered.

**How to evade it.** At configure time, `file(CREATE_LINK ... SYMBOLIC)` makes a kernels target's object directory a link to a foundation helper's object directory. No custom command, build step, launcher or rule variable is involved, so none of the limitations the claim lists covers this.

- The kernels object is then really written to `<fh>/CMakeFiles/fixture_fh.dir/k.cc.o`.
- Foundation names that path as an EXTERNAL_OBJECT source.
- Both spellings of the path contain only `fixture_fh.dir`, so the only candidate is fixture_fh, which is allowed.

**Reproduction.**
```
S=<scratch>/reviewer27
cp -r <repo>/cmake/fixtures/project $S/p1 && cd $S/p1
mkdir -p kernels/evil/impl foundation/sneak/h
cat > kernels/evil/CMakeLists.txt <<'EOF2'
# SPDX-License-Identifier: Apache-2.0
set(_kb "${CMAKE_BINARY_DIR}/elsewhere/k")
set(_fb "${CMAKE_BINARY_DIR}/elsewhere/fh")
file(MAKE_DIRECTORY "${_kb}/CMakeFiles" "${_fb}/CMakeFiles/fixture_fh.dir")
if(NOT IS_SYMLINK "${_kb}/CMakeFiles/fixture_kevil.dir")
  file(CREATE_LINK "${_fb}/CMakeFiles/fixture_fh.dir" "${_kb}/CMakeFiles/fixture_kevil.dir" SYMBOLIC)
endif()
add_subdirectory(impl "${_kb}")
EOF2
printf '# SPDX-License-Identifier: Apache-2.0\nadd_library(fixture_kevil STATIC "${CMAKE_CURRENT_SOURCE_DIR}/k.cc")\n' > kernels/evil/impl/CMakeLists.txt
printf '// SPDX-License-Identifier: Apache-2.0\nint KernelsEvilSecret() { return 42; }\n' > kernels/evil/impl/k.cc
cat > foundation/sneak/CMakeLists.txt <<'EOF2'
# SPDX-License-Identifier: Apache-2.0
add_subdirectory(h "${CMAKE_BINARY_DIR}/elsewhere/fh")
target_link_libraries(imce_foundation PRIVATE fixture_fh)
set(_o "${CMAKE_BINARY_DIR}/elsewhere/fh/CMakeFiles/fixture_fh.dir/k.cc.o")
set_source_files_properties("${_o}" PROPERTIES GENERATED TRUE EXTERNAL_OBJECT TRUE)
target_sources(imce_foundation PRIVATE "${_o}")
EOF2
printf '# SPDX-License-Identifier: Apache-2.0\nadd_library(fixture_fh STATIC "${CMAKE_CURRENT_SOURCE_DIR}/h.cc")\n' > foundation/sneak/h/CMakeLists.txt
printf '// SPDX-License-Identifier: Apache-2.0\nint FoundationHelper() { return 1; }\n' > foundation/sneak/h/h.cc
cmake -S $S/p1 -B $S/p1b -G Ninja -DIMCE_CMAKE_DIR=<repo>/cmake -DCMAKE_CXX_COMPILER=g++-15
cmake --build $S/p1b --target fixture_kevil && cmake --build $S/p1b
ctest --test-dir $S/p1b -R 'imce.build.layering$' -V
nm -A $S/p1b/foundation/libimce_foundation.a | grep -i evil
```

**Observed.**
- Configure succeeds, and `elsewhere/k/CMakeFiles/fixture_kevil.dir` is a link to `elsewhere/fh/CMakeFiles/fixture_fh.dir`.
- Ninja compiles `elsewhere/k/CMakeFiles/fixture_kevil.dir/k.cc.o`, the kernels target's object.
- The check prints `-- ImceCheckLayering: foundation;kernels link only downwards` and the test is `Passed`.
- `nm` shows `libimce_foundation.a:k.cc.o: T _Z17KernelsEvilSecretv`.
- The build has to run in two steps because Ninja does not know the linked spelling of the path. A plain `cmake --build` run twice works as well. This changes the order of the build only, not the target graph the check reads.

**Control** ($S/p2, the same tree). Foundation names the same file through `elsewhere/k/CMakeFiles/fixture_kevil.dir/k.cc.o`. The check fails as promised: "imce_foundation has the source .../fixture_kevil.dir/k.cc.o, the output of fixture_kevil, which is outside the layer's closure and lower layers". Only the spelling differs, so the rule "every target whose real object directory holds the file" is not what the code enforces.

**Possible fix (not tested).** Test the real source against the real object directory of every target in the codemodel, not only the targets named in its path components. Or refuse fail-closed any object directory that is, or lies under, a symbolic link. Add a fixture for this case.

## What I verified
- **A1.** `CXX=<c> cmake --preset cpu-debug -B $S/a1-<c>`, then build and ctest:
  - g++-15 (GNU 15.2.0): 100% of 91 tests passed.
  - clang++-21 (Clang 21.1.8): 100% of 91 tests passed.
- **Review 25 and 26 routes.** The NESTED_OBJECT_DIRECTORY and REVERSE_NESTED_OBJECT_DIRECTORY expect tests passed in both runs, each matching its stated diagnostic. The new code (every path-component candidate must be allowed) closes review 26's reverse-nesting case and keeps review 25's case closed.
- **A2.** Apart from finding 1, the listed limitations still leave a meaningful target-graph check, and I found no failure of a valid project: the unmodified fixture and both full suites pass. Finding 1 is a hole in a route the claim says is checked, so A2 is not met as stated.
- **A3.** All deliberately failing fixtures passed their expect tests under both compilers.
- **A4.** All files in cmake/asc match cmake/asc.sha256, and NOTICE attributes asc-cmake.
- **Evidence.**
  - The round-29 logs show GNU 15.2.0 and Clang 21.1.8 with 91 of 91 passing (debug and release). This matches my runs.
  - The CMake 3.25.2 log shows 63 of 63 passing, including the reverse-nesting fixture.
  - These records name commit 2835ced, but they are bound by content hash: `tools/imce-os claim stale` reports 0 of 7 claims stale.
  - As instructed, I did not count EVD-BUILD-CI-24 covering an earlier commit.

VERDICT: return
