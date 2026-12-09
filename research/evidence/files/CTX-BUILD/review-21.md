SUBJECT: 487b06f4c6b80212953dadebf7d7d9088e478929c6026ed96835437ed4912e89

Reviewer: claude-reviewer (a fresh agent given only the brief, the diff and AGENTS.md; it wrote none of the node). Local paths are shortened to <repo> and <scratch>.

Note on the subject: HEAD moved while I was reviewing. It went from b70aa61 to deddd0c, a commit that only adds records: EVD-BUILD-CI-22, actions-22.json, a STATUS update, and CLM-BUILD-CHECKS now cites CI-22 in place of CI-9. The brief built at b70aa61 gave `SUBJECT: aec4c4c9…`. The line above is what `tools/imce-os context build CTX-BUILD --stdout` gives now, at deddd0c, and this review covers that tree. No code changed between the two commits.

## Findings

### 1. A lower layer can compile in a higher layer's code by naming a helper's object file as a source, and the check passes (reproduced)

**The gap.** The check inspects a layer's sources only for their location: a source path must not lie in a higher layer's directories. It does not ask which target produced a source.

- The file-API codemodel lists every OBJECT library's object files as that target's `artifacts`. `_owner_of_<path>` already maps those paths to the owning target.
- A lower layer can name another target's object file as a plain source (`EXTERNAL_OBJECT`, `GENERATED`). The codemodel then records no target dependency. The producing target never enters the layer's closure, so it is never checked.
- The object file sits in the producing target's own object directory, not in any directory of a higher layer.
- The same object file given as a link library is refused, because a link library must be an artifact of a closure or lower-layer target (case E3 below). Given as a source, it is accepted.

**Reproduction (g++-15, CMake 4.4.4, Ninja).** Copy `cmake/fixtures/project` to `e1` and append to `e1/foundation/probe/CMakeLists.txt`. This is a foundation module file, so a module node may write it.

```cmake
add_library(fx_kobj OBJECT EXCLUDE_FROM_ALL "${CMAKE_SOURCE_DIR}/kernels/src/kernels.cc")
target_include_directories(fx_kobj PRIVATE "${CMAKE_SOURCE_DIR}/kernels/include")
set(_o "${CMAKE_CURRENT_BINARY_DIR}/CMakeFiles/fx_kobj.dir/__/__/kernels/src/kernels.cc.o")
set_source_files_properties("${_o}" PROPERTIES GENERATED TRUE EXTERNAL_OBJECT TRUE)
target_sources(imce_foundation PRIVATE "${_o}")
```

Then run:

```
cmake -S e1 -B e1b -G Ninja -DIMCE_CMAKE_DIR=<repo>/cmake -DCMAKE_CXX_COMPILER=g++-15
cmake --build e1b
ctest --test-dir e1b -R imce.build.layering -V
```

**Observed.**
- `-- ImceCheckLayering: foundation;kernels link only downwards` and `1/1 Test #3: imce.build.layering ... Passed`.
- `nm -C e1b/foundation/libimce_foundation.a` shows `kernels.cc.o: T FixtureKernels()`. foundation's archive now holds the kernels code. Ninja builds the EXCLUDE_FROM_ALL object through the file edge.
- The codemodel for `imce_foundation`:
  - dependencies `[]`;
  - sources include `<e1b>/foundation/probe/CMakeFiles/fx_kobj.dir/__/__/kernels/src/kernels.cc.o`.
- The codemodel for `fx_kobj`:
  - source `kernels/src/kernels.cc`;
  - artifact `foundation/probe/CMakeFiles/fx_kobj.dir/./__/__/kernels/src/kernels.cc.o`.

**Controls.**
- **E2 is caught.** The same helper added through `target_sources(imce_foundation PRIVATE "$<TARGET_OBJECTS:fx_kobj>")` records a dependency. The check then fails with "Layer foundation links upward to imce_kernels (fx_kobj has the source …/kernels/src/kernels.cc)".
- **E3 is caught.** The same `.o` given with `target_link_libraries(imce_foundation PRIVATE <obj>)` fails with "imce_foundation_link has the raw argument '…fx_kobj.dir/__/__/kernels/src/kernels.cc.o', which is not on the allowlist".

**Why it counts.** The route uses only `add_library`, `target_sources` and source properties, with no custom command, launcher, rule variable, configure-time copy or run-time resolution. Both facts it relies on are in the target graph the claim says is read: foundation's source is `fx_kobj`'s artifact, and `fx_kobj` compiles `kernels/src/kernels.cc`. It is review 20's finding without the target dependency: kernels code enters foundation's archive through an object library.

The one limitation that could be cited is "the changes custom commands or build steps make to the filesystem". But the object file here is not an unrecorded side effect: the codemodel lists it as `fx_kobj`'s artifact, and the check already uses that list for link libraries. As written, CLM-BUILD-LAYERS and build.json read as covering what a layer compiles: they say helpers are inspected and higher-layer source files fail. They do not say that a source naming another target's artifact is accepted without inspecting that target.

**Suggested fix (not tested).** Treat a source that is in `_artifacts` like a link library. Accept it only if its owner is in the layer's closure or ranks at or below the layer; otherwise report it. An alternative is to add the owner to the closure walk. Add a failing fixture for this case. Alternatively, the claim could state this route as not inspected.

## What I verified

- **The review 20 fix.**
  - The dependency test now uses `_imce_target_rank` for every dependency, so any probe listed in `IMCE_CHECK_TARGETS_<higher>` is flagged.
  - Fixture PROBE_DEPENDENCY (deferred, probe cut loose from IMCE::kernels, kernels source, `target_link_libraries(imce_foundation PRIVATE imce_kernels_object_consumer)`) fails with "Layer foundation links upward to imce_kernels_object_consumer".
  - In both of my runs, `imce.build.layering.fixture_fails.probe_dependency` passed against its regex.
  - build.json and CLM-BUILD-LAYERS gained only "(its consumer probes included)", which matches the code.
- **A1.**
  - `cmake --preset cpu-debug -B <scratch>`, the build, then `ctest`: 85/85 with GNU 15.2.0 and 85/85 with Clang 21.1.8.
  - `git status` inside the repository is unchanged; only `.claude/settings.json` shows.
- **A2.**
  - The four STATIC targets exist in order, each linking the one below PUBLIC.
  - Modules are found by a CONFIGURE_DEPENDS glob at any depth, and the late-module and late-header fixtures pass.
  - Outside finding 1, the routes I tried were all caught by the check: a `$<TARGET_OBJECTS>` helper, an object file as a link library, and the routes the existing fixtures cover.
  - Valid builds pass: 85/85 on both compilers. In my judgement the stated limitations still leave the A2 check meaningful for graph-level routes, once finding 1 is fixed.
- **A3.**
  - build.yml runs both presets with both compilers through CXX on ubuntu-26.04.
  - EVD-BUILD-CI-22 (actions-22.json) shows push and pull_request runs at headSha b70aa61, with all 4 matrix jobs successful.
  - The failing fixtures for format, SPDX, tidy, -Werror and layering fail with their own diagnostics; their regex tests pass.
  - The -Werror control log shows the fixture test failing when IMCE_WARNINGS_AS_ERRORS=OFF.
- **A4.**
  - `sha256sum -c cmake/asc.sha256` inside cmake/asc reports no mismatches.
  - NOTICE attributes asc-cmake.
- **Evidence integrity.**
  - The round-22 logs show the right compilers and 85/85 for both presets, the CMake 3.25.2 log shows 57/57, and the -Werror control shows exit 8 with the fixture detected.
  - EVD records carry commit b0c6d6f, but their tested-input hashes are current: `tools/imce-os claim stale` reports "0 stale of 7 claims", and `validate` reports OK.

VERDICT: return
