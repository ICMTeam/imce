SUBJECT: 02adb798d9a371d3639cce2d9652fe07b4a5616052b4faaa694f68d1dc6ef31e

# Review of CTX-BUILD (aaaf050..b0c6d6f)

Reviewer: claude-reviewer (a fresh agent given only the brief, the diff and AGENTS.md; it wrote none of the node). Local paths are shortened to <repo> and <scratch>.

I made no changes inside the repository. All builds ran under `<scratch>/reviewer12/` with g++-15 (GCC 15.2.0), clang++-21 (Clang 21.1.8) and Ninja. `git status` still shows only `.claude/settings.json`, which is outside this node.

## Findings

### 1. A lower layer can depend on a higher layer's consumer probe, and the check misses it (reproduced)

**The gap.** The check fails on "a dependency on a higher layer". In `cmake/ImceCheckLayering.cmake` the dependency test only flags a dependency whose name is exactly `imce_<layer>`:

```cmake
string(REGEX REPLACE "^imce_" "" _other_layer "${_other}")
list(FIND IMCE_CHECK_LAYERS "${_other_layer}" _other_rank)
if(_other MATCHES "^imce_" AND _other_rank GREATER _rank)
```

The check itself ranks a higher layer's probes (`imce_kernels_*_consumer`) as part of that layer, through `_imce_target_rank`. That rank also stops the closure walk ("a higher one is upward"). So a lower layer's dependency on such a probe is neither flagged nor walked into, and the probe's sources are never checked against the lower layer.

**Why the object probe works.** A static, shared or executable probe would still be caught by the link-library artifact check. An OBJECT probe is not: its object files go straight into the lower layer's archive, and their path is `<build>/CMakeFiles/imce_kernels_object_consumer.dir/...`. That path lies in none of kernels' directories, so the source check misses it too.

**Reproduction.** Copy `cmake/fixtures/project` to `p2` and append to `p2/CMakeLists.txt`:

```cmake
function(_rv_probe)
  set_property(TARGET imce_kernels_object_consumer PROPERTY LINK_LIBRARIES "")
  set_property(TARGET imce_kernels_object_consumer PROPERTY INTERFACE_LINK_LIBRARIES "")
  set_property(TARGET imce_kernels_object_consumer PROPERTY SOURCES
    "${CMAKE_SOURCE_DIR}/kernels/src/kernels.cc")
  target_include_directories(imce_kernels_object_consumer PRIVATE
    "${CMAKE_SOURCE_DIR}/kernels/include")
  target_link_libraries(imce_foundation PRIVATE imce_kernels_object_consumer)
endfunction()
cmake_language(DEFER DIRECTORY "${CMAKE_SOURCE_DIR}" CALL _rv_probe)
```

The first two lines remove the probe's link to IMCE::kernels; without them CMake reports a dependency cycle. The same code could sit in any foundation module's CMakeLists.txt. Then run:

```
cmake -S p2 -B b2 -G Ninja -DIMCE_CMAKE_DIR=<repo>/cmake -DCMAKE_CXX_COMPILER=g++-15
cmake --build b2
ctest --test-dir b2 -R imce.build.layering
```

**Observed.**
- `1/1 Test #3: imce.build.layering ... Passed` and `100% tests passed out of 1`.
- `nm -C b2/foundation/libimce_foundation.a` shows `T FixtureKernels()`, the kernels function from `kernels/src/kernels.cc`. foundation's archive now holds kernels code.
- The codemodel for `imce_foundation` gives:
  - dependencies `['imce_kernels_object_consumer::@…']`;
  - sources including `…/b2/CMakeFiles/imce_kernels_object_consumer.dir/kernels/src/kernels.cc.o`.

**Why it counts.** This is a plain target-graph dependency of foundation on a kernels-layer target, made with `target_link_libraries` and property edits only. CLM-BUILD-LAYERS and build.json say this route is checked ("fails on a dependency on a higher layer"). No limitation the claim lists covers it: no launcher, custom command, configure-time copy or run-time resolution is involved. It uses the same DEFER-on-a-probe technique as review 19's finding 2, which was accepted as in scope.

**Suggested fix (not tested).** Flag any dependency `_other` whose `_imce_target_rank` is greater than `_rank`, rather than matching only the `imce_<layer>` name. Add a failing fixture for it, such as this OBJECT-probe case.

## What I verified

- **SUBJECT.** Copied from `tools/imce-os context build CTX-BUILD --stdout`.
- **Latest commit (run-path rule).**
  - `_imce_library_allowed` refuses a run-path directory in two cases: it lies inside a higher layer's directories, or it lies inside the project and holds no artifact of the layer's closure or of a lower layer. Relative directories and empty `:` elements are refused as well; I checked that CMake keeps empty list items, and they then fail `IS_ABSOLUTE`.
  - `$ORIGIN` is resolved against the inspected target's artifact.
  - The `_foreign` shadowing rule and `_dir_libraries` are removed.
  - The new wording of CLM-BUILD-LAYERS and build.json matches the code exactly. That includes the new limitation: which file the loader picks at run time is not inspected.
  - The new `fixture_passes.shared_output_directory` control (one `lib/` directory for every layer) passes.
  - Not a defect, given the listed limits: `$ORIGIN` is judged only from where the probes sit, so a layer's real consumers elsewhere (e.g. its tests in `<build>/foundation`) can end up with a run path into a higher layer's build directory. Using that still needs run-time name resolution, and the claim lists both run-time resolution and consumer-dependent requirements as not inspected.
- **A1.** I ran `cmake --preset cpu-debug -B <scratch>`, the build and `ctest` with each compiler. Both g++-15 and clang++-21 passed 84 of 84. That includes every `fixture_fails.*` test with its expected-diagnostic regex, the format, SPDX, tidy, -Werror, vendored and late-module tests.
- **A2.** The four targets exist in order, and modules are found by glob at any depth. The layering check is sound for the other routes I tried or read, except finding 1.
- **A3.**
  - `build.yml` runs both presets with both compilers through CXX.
  - The deliberately failing fixtures fail for their stated reasons; my runs and the round-21 logs agree.
  - EVD-BUILD-CI-9 dates from an older `cmake/` tree. `build.yml` is unchanged since then, and the current tree's behaviour is shown by the round-21 local runs.
- **A4.**
  - All 11 files under `cmake/asc` match `cmake/asc.sha256`.
  - Every file in that directory is on the allowlist.
  - NOTICE attributes asc-cmake at commit 8a7dcba (version 0.1.0).
- **Evidence integrity.**
  - The round-21 logs show GCC 15.2.0 and Clang 21.1.8 at 84/84 for both presets.
  - The CMake 3.25.2 log shows 56/56.
  - The -Werror control shows the fixture failing when warnings are not errors.
  - Each source file's sha256 matches its record.
  - `tools/imce-os claim stale` reports 0 stale, and `validate` passes.

VERDICT: return
