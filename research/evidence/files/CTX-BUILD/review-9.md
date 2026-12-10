SUBJECT: 7c4782b1b0307e75241a9375372c5104bf05d9dc2194da104ba3e48375d9c32a

# Independent review of CTX-BUILD (aaaf050..HEAD plus working tree)

Reviewer: claude-reviewer (a fresh agent given only the brief, the diff and AGENTS.md; it wrote none of the node).

**Result: return.** A1, A3 and A4 hold. A2 does not. I reproduced three ways for foundation to link or compile in kernels code, and `imce.build.layering` passes each one. The CLM-BUILD-LAYERS statement and the `research/interfaces/build.json` text therefore say more than is true.

Every reproduction below used a copy of `cmake/fixtures/project` in `<scratch>/reviewer/v_<name>`. The `<code>` shown was appended to the copy's `CMakeLists.txt`. Each copy was then built and tested with:

```
cmake -S v_<name> -B b_<name> -G Ninja -DIMCE_CMAKE_DIR=<repo>/cmake -DCMAKE_CXX_COMPILER=g++-15
cmake --build b_<name>
ctest --test-dir b_<name>
```

## Findings

### 1. A higher layer's library passes the check when it is linked by its file path (reproduced)

`_imce_library_allowed` accepts any link token that is an artifact of any target in the build, including `imce_kernels` and `imce_engine`. The comment says such a token's "layer is checked through the dependency graph". It is not: a library given by its full path creates no target dependency in the codemodel. Ninja still orders the build through the file dependency, so the build also succeeds.

Repro (`v_artifact2`):
```cmake
target_link_libraries(imce_foundation INTERFACE "${CMAKE_BINARY_DIR}/kernels/libimce_kernels.a")
```
Two further changes to the copy:
- `foundation/src/foundation.cc` became `int FixtureKernels(); int FixtureFoundation(); int FixtureFoundation() { return FixtureKernels() - 1; }`.
- A new module `foundation/clock2` was added, whose test calls `FixtureFoundation()`.

Observed:
- `build.ninja` gives `imce_foundation_link` and the shared and module consumers `LINK_LIBRARIES = foundation/libimce_foundation.a  kernels/libimce_kernels.a`.
- ctest prints `imce.build.layering ... Passed`, `imce.foundation.clock2.uses ... Passed`, `100% tests passed out of 6`.
- Control: the same copy without the appended line fails to link with `foundation.cc:(.text+0x9): undefined reference to 'FixtureKernels()'`.

So foundation depends on kernels code and the check passes. This contradicts the claim "fails on a dependency on a higher layer ... any raw ... link argument outside a flag allowlist that cannot name a file, directory or library". It also contradicts the script header's "no spelling ... can carry a dependency past the check".

Fix: accept an artifact token only if its owning target's layer is at or below the inspected layer. Alternatively, accept it only if that target is also in the codemodel `dependencies` of the inspected target. Add a failing fixture for this case.

### 2. Archiver options are never inspected, so a higher layer's object file can go into a lower layer's archive (reproduced)

For a static library, CMake's codemodel puts raw arguments under `archive.commandFragments`, not `link.commandFragments`. `ImceCheckLayering.cmake` reads only `link` and `compileGroups`.

Repro (`v_archive`):
```cmake
set_property(TARGET imce_foundation PROPERTY STATIC_LIBRARY_OPTIONS
  "${CMAKE_BINARY_DIR}/kernels/CMakeFiles/imce_kernels.dir/src/kernels.cc.o")
```
Observed:
- The build succeeded and `100% tests passed out of 5`, layering included.
- `ar t b_archive/foundation/libimce_foundation.a` lists `kernels.cc.o foundation.cc.o nested.cc.o probe.cc.o`.
- The codemodel for `imce_foundation` holds `archive: {commandFragments: [{fragment: '.../kernels/CMakeFiles/imce_kernels.dir/src/kernels.cc.o', role: 'flags'}]}`, and the script never reads it.

This is a raw argument outside the allowlist that names a higher layer's file, which the claim says fails. Fix: run the archive fragments through `_imce_check_raw` with the flag allowlist, and add a fixture.

### 3. Helper targets are not inspected, so a layer can take in a higher layer's headers and sources through one (reproduced)

Only `imce_<layer>`, `imce_<layer>_link` and the four consumer probes are inspected. The upward-dependency test only matches targets named `imce_<higher>`.

Repro (`v_bridge`):
```cmake
add_library(fixture_bridge STATIC "${CMAKE_SOURCE_DIR}/kernels/src/kernels.cc")
target_include_directories(fixture_bridge PRIVATE "${CMAKE_SOURCE_DIR}/kernels/include")
target_link_libraries(imce_foundation PUBLIC fixture_bridge)
```
Observed: the build succeeded and `imce.build.layering ... Passed`.

Foundation's consumers now link kernels' code, compiled against kernels' include root. The include root is caught only on the inspected targets, not on `fixture_bridge`, which is linked into foundation.

A related variant also passes the check (`v_source`): `target_sources(imce_foundation PRIVATE "${CMAKE_SOURCE_DIR}/kernels/src/kernels.cc")`.

The INDIRECT and LINK_DIRECT fixtures show that a helper is caught when it links `IMCE::kernels`, but not when it carries kernels' code or includes privately. Either the check must cover every target linked into a layer, plus sources owned by a higher layer's directories, or the claim must state the limit.

### 4. Ordinary CMake target properties trip the allowlist (reproduced; makes a valid project fail)

The allowlist treats flags that CMake generates as if they were raw arguments.
- **IPO** (`v_lto`): `set_property(TARGET imce_foundation PROPERTY INTERPROCEDURAL_OPTIMIZATION ON)` fails with `imce_foundation has the raw argument '-flto=auto', which is not on the allowlist`.
- **Precompiled headers** (`v_pch`): `target_precompile_headers(...)` fails with `raw argument '-x'`, `'c++-header'`, `'-include'` and the generated `.../cmake_pch.hxx`.

`build.json` presents the allowlist as limiting raw arguments while a layer reaches other code "only through CMake targets". These, however, are standard target properties that a module would reasonably use. The second test proves only that a precompiled header is refused. A header from a higher layer would be refused too, but for the wrong reason.

This finding is lower severity than 1–3, but it is the "rejects something CMake generates for normal targets" case. Either list these as deliberately refused in `build.json` and the claim, or handle them.

### Note on CI evidence (not a separate defect)

The only hosted-CI record, EVD-BUILD-CI-9, is bound to commit `9dc3a32`. Its tested `cmake` and `research/interfaces/build.json` hashes are the older ones (`8c3e15...` and `b514ea...`). The current tree has `7725808...` and `e163f1...`, which includes the uncommitted allowlist rewrite. So the current check and fixture set have never run in CI. The workflow file itself is unchanged, and `tools/imce-os claim stale` reports 0 stale. CLM-BUILD-CHECKS' "CI builds and tests every CPU preset" is about the workflow, so this does not by itself overstate the claim. Even so, CI should run on the final tree before acceptance.

## What I verified

- **A1:** Ran `CXX=g++-15 cmake --preset cpu-debug -B <scratch>` and the same with `CXX=clang++-21`, then `cmake --build` and `ctest` on each. Both exited 0 with all 56 tests passed. The repository working tree was unchanged before and after (23 status entries).
- **A1 evidence logs:** The `-10` logs `a1-gcc-15-10.log`, `a1-clang-21-10.log`, `release-*-10.log` and `layering-cmake-3.25-10.log` show the stated compilers (GNU 15.2.0, Clang 21) and pass counts (56/56; 28 under 3.25). Their tested inputs match the current tree per `imce-os validate` (OK) and `claim stale` (0 stale).
- **A3:** The format, tidy, tidy-header, SPDX (three failing cases, four passing) and -Werror fixtures each require their fixture file and match the check's own diagnostic. The -Werror mutation control (`werror-control-10.txt`, `IMCE_WARNINGS_AS_ERRORS=OFF` leading to ctest exit 8) shows the failure comes from the inherited policy. The CI matrix covers both presets and both compilers on `ubuntu-26.04`.
- **A4:** All 11 files in `cmake/asc` pass `sha256sum -c ../asc.sha256` and are byte-identical to `git show 8a7dcba:<file>` in `../imce-refs/asc-cmake`. `NOTICE` names the source, commit, licence, destination and unit.
- **Raw-argument tokenisation:** A `-D` option carrying `$(...)` or backticks is escaped by CMake for Ninja (`\$$(...)`), so `separate_arguments` matches what the shell sees. No evasion there.
- **What the check does catch:** `$<TARGET_OBJECTS:imce_kernels>` in foundation's sources is correctly caught as an upward dependency.

VERDICT: return
