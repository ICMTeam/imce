SUBJECT: f757d577f2154901e0bb7b42100e82b98af2b1c1a61629a683e12a591a4f700b

# Review of CTX-BUILD (aaaf050..4720afb)

Reviewer: claude-reviewer (a fresh agent given only the brief, the diff and AGENTS.md; it wrote none of the node). Local paths are shortened to <repo> and <scratch>.

All reproductions were done in scratch only, under `<scratch>/reviewer11/`, with CMake 4.4.4, g++-15 (GCC 15.2.0), Ninja and glibc 2.43. Nothing inside the repository was changed.

Every reproduction below starts from a copy of `cmake/fixtures/project`. It is configured and tested with:

```
cmake -S pX -B bX -G Ninja -DIMCE_CMAKE_DIR=<repo>/cmake -DCMAKE_CXX_COMPILER=g++-15
cmake --build bX
ctest --test-dir bX -R imce.build.layering
```

Three of the findings use the same `kernels/z.cc`:

```cpp
// SPDX-License-Identifier: Apache-2.0
#include <cstdio>
__attribute__((constructor)) static void Announce() { std::puts("KERNELS CODE RUNS IN FOUNDATION PROBE"); }
extern "C" int kernels_z_marker() { return 7; }
```

They also append the same lines to `foundation/CMakeLists.txt`, which is review 18's run path:

```cmake
target_link_libraries(imce_foundation INTERFACE -Wl,--no-as-needed -lz "-Wl,-rpath,${CMAKE_BINARY_DIR}")
```

## Findings

### 1. The new rule against shadowing run paths misses the loader's `glibc-hwcaps` subdirectories (reproduced)

**What the fix does.** It inspects only the run-path directory itself, through `_dir_libraries_<dir>`. glibc 2.33 and later also searches `<runpath>/glibc-hwcaps/x86-64-v{4,3,2}/` before `<runpath>/`. A kernels library placed there shadows a system library that foundation is allowed to use.

**Change.** Append to `kernels/CMakeLists.txt`:

```cmake
add_library(kernels_z SHARED "${CMAKE_CURRENT_SOURCE_DIR}/z.cc")
set_target_properties(kernels_z PROPERTIES OUTPUT_NAME z SUFFIX ".so.1"
  LIBRARY_OUTPUT_DIRECTORY "${CMAKE_BINARY_DIR}/glibc-hwcaps/x86-64-v2")
target_link_libraries(imce_kernels PRIVATE kernels_z)
```

**Observed.**
- `imce.build.layering` reports `100% tests passed out of 1`.
- `readelf -d bA/imce_foundation_link` shows `NEEDED [libz.so.1]` and `RUNPATH [.../bA]`.
- `ldd` shows `libz.so.1 => .../bA/glibc-hwcaps/x86-64-v2/libz.so.1`, which is the kernels library.
- Running `bA/imce_foundation_link` prints `KERNELS CODE RUNS IN FOUNDATION PROBE`.

**Why it counts.** The route is the run path, which the claim says is checked. The claim says the directory holds "no shared or module library of any other target ... since the loader would find it by name", but the loader finds it by name one level down.

**What would close it.** Review 18's alternative would: refuse a project run-path directory below which any foreign library lies. Another way is to refuse artifacts written outside their own layer's directories.

### 2. Consumer probes are exempted by target name, but a higher layer can rename its probe's output (reproduced)

**What the fix does.** `_dir_libraries` skips any target matching `^imce_.*_consumer$`. The stated reason is that the probes' "names start with libimce_, which no allowed link item can request". That holds only for the default `OUTPUT_NAME`.

**Change.** A kernels module defers past `_imce_finish` and renames its own shared probe. Append to `kernels/CMakeLists.txt`:

```cmake
function(_kz)
  set_target_properties(imce_kernels_shared_consumer PROPERTIES OUTPUT_NAME z
    SUFFIX ".so.1" EXCLUDE_FROM_ALL OFF)
  target_sources(imce_kernels_shared_consumer PRIVATE "${CMAKE_SOURCE_DIR}/kernels/z.cc")
endfunction()
cmake_language(DEFER DIRECTORY "${CMAKE_SOURCE_DIR}" CALL _kz)
```

**Observed.**
- The layering test passes (`100% tests passed out of 1`).
- `bD/libz.so.1` exists, and `ldd` resolves `libz.so.1` for `imce_foundation_link` to it.
- The probe prints `KERNELS CODE RUNS IN FOUNDATION PROBE`.

The exemption should key on the artifact's file name, which the codemodel already gives, not on the target name.

### 3. The rule counts only SHARED and MODULE targets, so a kernels executable linked with `-shared` shadows unseen (reproduced)

The fix filters `_dir_libraries` by codemodel type `SHARED_LIBRARY` or `MODULE_LIBRARY`. A target outside every closure is never inspected, so its link options are not checked either.

**Change.** Append to `kernels/CMakeLists.txt`:

```cmake
add_executable(kernels_z "${CMAKE_CURRENT_SOURCE_DIR}/z.cc")
set_target_properties(kernels_z PROPERTIES OUTPUT_NAME libz.so.1
  POSITION_INDEPENDENT_CODE ON RUNTIME_OUTPUT_DIRECTORY "${CMAKE_BINARY_DIR}")
target_link_options(kernels_z PRIVATE -shared)
```

**Observed.**
- The layering test passes.
- `file bB/libz.so.1` reports `ELF 64-bit LSB shared object`.
- `ldd` resolves foundation's `libz.so.1` to it, and the probe prints the kernels message.

This is weaker than findings 1 and 2, because the claim's wording is "shared or module library of any other target". Still, the artifact is a shared library in every sense the loader cares about. The rule should consider every artifact in the directory, not only targets of library type.

### 4. A normal project fails: one shared-library output directory for all layers (reproduced)

**Change.**
- Set `CMAKE_LIBRARY_OUTPUT_DIRECTORY` to `${CMAKE_BINARY_DIR}/lib` in the top-level file, before `include(ImceBuild)`. This is a very common layout.
- Add one SHARED helper per layer, each linked only by its own layer:
  - `foundation_helper` (from `foundation/h.cc`), with `target_link_libraries(imce_foundation PUBLIC foundation_helper)`.
  - `kernels_helper` (from `kernels/h.cc`), with `target_link_libraries(imce_kernels PUBLIC kernels_helper)`.

**Observed.**

```
imce.build.layering ...***Failed
Layer foundation: imce_foundation_link has the raw argument '-Wl,-rpath,.../bC/lib', which is not on the allowlist
```

The same line appears for `imce_foundation_shared_consumer` and `imce_foundation_module_consumer`.

The run path is CMake's own build RPATH, and nothing links upward. The claim text does disclose the rule ("holding no shared or module library of any other target"), so this is not a wording defect. It is a valid, downward-only project that the check rejects (criterion (c)), and the message misreports a CMake-generated run path as a raw user argument. If the restriction is intended, the claim and `build.json` should name this layout as unsupported. Otherwise the rule needs another formulation, for example inspecting `DT_NEEDED` names against the directory's contents.

## What I verified

- **SUBJECT.** Taken from `tools/imce-os context build CTX-BUILD --stdout`.
- **A1.** `cmake --preset cpu-debug -B <scratch>` plus build and `ctest` passed 84 of 84 with CXX=g++-15 (GCC 15.2.0) and 84 of 84 with CXX=clang++-21 (Clang 21.1.8). The round-20 logs show the same compilers, 84 of 84 for both presets, and 56 of 56 for CMake 3.25.2. Each includes `fixture_fails.rpath_shadow`, which exists only in the new code, so the logs come from the reviewed tree. The records name `abde9a2` as base commit, with content hashes of the tested inputs.
- **Review 18's fixes.**
  - Review 18's exact reproduction (a kernels `libz.so.1` in the build root) is now refused. The `RPATH_SHADOW` fixture fails for its stated reason: without the `_foreign` test the run path would be accepted, and the expected regex names the run-path argument.
  - The versioned real-name mapping (`^(.*\.so)(\.[0-9]+)+$` back to the namelink artifact) is sound for numeric versions. It is exercised by the `GENERATED_LINK_FLAGS` control.
  - The shadowing rule itself is incomplete (findings 1-3).
- **Rest of `ImceCheckLayering.cmake` and `ImceBuild.cmake`.** I read both in full: closure walk, include, source and symlink ownership, allowlists and refusals, probe creation and the layer map. I found no further checked-route bypass beyond the run-path findings.
- **A4.** All 11 files under `cmake/asc` match `cmake/asc.sha256`, and NOTICE attributes asc-cmake.
- **A3.** The format, SPDX, tidy, `-Werror` and vendored tests pass, with the deliberately failing fixtures passing as expected-failures, in both of my runs.

VERDICT: return
