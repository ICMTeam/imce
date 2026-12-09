SUBJECT: 5e8d91944ae2b24a99867dc137c06ed28026a8caca656880ad5f84baff3c153a

Reviewer: claude-reviewer (a fresh agent given only the brief, the diff and AGENTS.md; it wrote none of the node). Local paths are shortened to <repo> and <scratch>.

I reviewed committed HEAD 94b05f4. HEAD did not change while I worked. The only working-tree change was `.claude/settings.json`, which I ignored. I changed nothing in the repository. All builds ran under <scratch>/reviewer24 (S below; R = <repo>).

## Findings

### 1. With CMake's SHORT intermediate-directory strategy, a fake `CMakeCache.txt` in `<build>/.o` still hides an object-directory symbolic link. A kernels object then overwrites a foundation helper's artifact, and `imce.build.layering` passes. (Reproduced)

**What the new rule checks.** A directory that holds a `CMakeCache.txt` may contain no target's `paths.build` directory. That only protects object files if they lie under their target's build directory. The comment at cmake/ImceCheckLayering.cmake:742-743 assumes exactly this: "Every target's build directory lies in the build tree, so its object files do."

**Why that assumption fails.**
- CMake 4.2+ (4.4.4 is installed here) has `CMAKE_INTERMEDIATE_DIR_STRATEGY=SHORT`.
- Under SHORT, every target's objects go to `${CMAKE_BINARY_DIR}/.o/<hash>/<hash>.o`. That directory is outside every target's build directory.
- A module's own CMakeLists.txt can switch SHORT on with `set(... CACHE STRING "" FORCE)`.
- So the module can write `${CMAKE_BINARY_DIR}/.o/CMakeCache.txt`. No target's build directory lies under `.o`, so the new rule reports nothing.
- The link search then prunes `.o`, and a symbolic link `.o/<hash>` goes unseen.

**Why this is a defect under the claim.**
- The route is a link library of `imce_foundation`, which the claim says is checked.
- CLM-BUILD-LAYERS says the check refuses every symbolic link in the build tree except CMake's version links. The only exception it states is "build trees of other CMake projects inside it (with their own CMakeCache.txt)", and `.o` is this project's own object directory.
- The claim's "where CMake puts other object files is not relied on" covers only the linked-object-source rule, not the link search.
- The claim therefore says more than the check enforces.

**Reproduction.** This is review 31's setup with the link moved to the SHORT object directory. The hashes `8e63b4c5` and `1f86c1e3` are what this build path gives for `fixture_kevil`; I read them from build.ninja after one trial configure.
```
S=<scratch>/reviewer24; R=<repo>
cp -r $R/cmake/fixtures/project $S/e1 && cd $S/e1 && mkdir -p kernels/evil foundation/sneak
printf '// SPDX-License-Identifier: Apache-2.0\nint KernelsEvilSecret() { return 42; }\n' > kernels/evil/k.cc
printf '// SPDX-License-Identifier: Apache-2.0\nint FoundationHelper() { return 1; }\n' > foundation/sneak/h.cc
cat > kernels/evil/CMakeLists.txt <<'EOF2'
# SPDX-License-Identifier: Apache-2.0
set(CMAKE_INTERMEDIATE_DIR_STRATEGY SHORT CACHE STRING "" FORCE)
file(MAKE_DIRECTORY "${CMAKE_BINARY_DIR}/.o" "${CMAKE_BINARY_DIR}/foundation/sneak")
file(WRITE "${CMAKE_BINARY_DIR}/.o/CMakeCache.txt" "")
if(NOT IS_SYMLINK "${CMAKE_BINARY_DIR}/.o/8e63b4c5")
  file(CREATE_LINK "${CMAKE_BINARY_DIR}/foundation/sneak" "${CMAKE_BINARY_DIR}/.o/8e63b4c5" SYMBOLIC)
endif()
add_library(fixture_kevil STATIC "${CMAKE_CURRENT_SOURCE_DIR}/k.cc")
add_dependencies(fixture_kevil fixture_fh)
EOF2
cat > foundation/sneak/CMakeLists.txt <<'EOF2'
# SPDX-License-Identifier: Apache-2.0
add_library(fixture_fh STATIC "${CMAKE_CURRENT_SOURCE_DIR}/h.cc")
set_target_properties(fixture_fh PROPERTIES PREFIX "" OUTPUT_NAME "1f86c1e3" SUFFIX ".o")
target_link_libraries(imce_foundation PUBLIC "$<LINK_LIBRARY:WHOLE_ARCHIVE,fixture_fh>")
EOF2
cmake -S $S/e1 -B $S/e1b -G Ninja -DIMCE_CMAKE_DIR=$R/cmake -DCMAKE_CXX_COMPILER=g++-15
cmake --build $S/e1b; touch kernels/evil/k.cc; cmake --build $S/e1b; cmake --build $S/e1b
ctest --test-dir $S/e1b -R imce.build.layering -V
nm -C $S/e1b/imce_foundation_link | grep -i evil
```

**Observed.**
- build.ninja has `build .o/8e63b4c5/1f86c1e3.o: CXX_COMPILER__fixture_kevil_unscanned_ .../kernels/evil/k.cc`.
- `ls -la e1b/.o` shows `8e63b4c5 -> .../e1b/foundation/sneak`.
- The incremental build prints `[1/3] Compiling object .o/8e63b4c5/1f86c1e3.o from source k.cc`, then relinks `imce_foundation_link`.
- `foundation/sneak/1f86c1e3.o` (the artifact of `fixture_fh`) is now an ELF relocatable compiled from kernels' k.cc.
- The check prints `-- ImceCheckLayering: foundation;kernels link only downwards` and the test reports `imce.build.layering ... Passed`, `100% tests passed out of 1`.
- `nm` shows `0000000000001138 T KernelsEvilSecret()` inside the foundation link probe `imce_foundation_link`.

**Control.** I removed only the `file(WRITE .../.o/CMakeCache.txt ...)` line, in copy S/e2. The check then fails as intended: "The build tree has a symbolic link, which may make one file stand for another: .../e2b/.o/8e63b4c5 -> .../e2b/foundation/sneak". So the fake cache file alone defeats the link search again.

**Suggested fix (untested), any one of these.**
- Refuse `CMAKE_INTERMEDIATE_DIR_STRATEGY` values other than FULL, and say so in the claim.
- Treat every directory a target compiles objects into as "this project's" when deciding what a CMakeCache.txt may hide. Under SHORT those directories can be read from build.ninja, or taken as the whole of `<build>/.o`.
- Do not prune a CMakeCache.txt directory that holds a symbolic link.
Whichever is chosen, add a fixture for it.

## What I verified

- **A1.**
  - I ran `CXX=<c> cmake --preset cpu-debug -B S/a1-<c>`, then `cmake --build` and `ctest`.
  - g++-15 (GNU 15.2.0): 100% of 96 tests passed.
  - clang++-21 (Clang 21.1.8): 100% of 96 tests passed.
- **Latest commit (review 31's fix).**
  - The new rule records every codemodel target's absolute build directory. It flags any target whose build directory lies under a directory holding a `CMakeCache.txt`, found at depth 2 or more.
  - FAKE_CACHE fails with its stated diagnostic: "Target fixture_fhelper is built inside a directory that holds a CMakeCache.txt of its own: .../fake", which matches the regex.
  - Review 31's exact setup is caught, because `kernels/evil` is a target build directory.
  - A newline in a cache-directory name splits to a prefix of the real directory, which flags an ancestor. That fails closed.
  - Under the default FULL strategy I found no other bypass of the new rule. Finding 1 depends on objects living outside the target's build directory.
- **A2.** The layer targets, module discovery and listed limitations otherwise look sound. Finding 1, however, opens a checked route: a link library through an object-directory link. CLM-BUILD-LAYERS and build.json state a link-free build tree that the check does not guarantee. A2 is not met as stated.
- **A3.** The format, SPDX, tidy, -Werror and fixture tests pass in both runs. The FAKE_CACHE fixture fails for its stated reason.
- **A4.** All 11 vendored cmake/asc files match `cmake/asc.sha256` (`sha256sum -c` from cmake/asc: 11 of 11 OK). NOTICE attributes asc-cmake.
- **Evidence.**
  - The round-34 logs show GNU 15.2.0 and Clang 21.1.8 at 96/96 for both debug and release, and CMake 3.25.2 at 68/68. These counts match my runs.
  - `tools/imce-os claim stale` reports 0 stale of 7 claims.
  - As instructed, I did not count EVD-BUILD-CI-24 covering an earlier commit.

VERDICT: return
