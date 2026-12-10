SUBJECT: 5f14b87b1fc0ffeca886bdfb762df991985bfce9f02a3fb006beffd2baa6ee13

# Independent review of CTX-BUILD (aaaf050..HEAD plus working tree)

Reviewer: claude-reviewer (a fresh agent given only the brief, the diff and AGENTS.md; it wrote none of the node).

**Result: return.** A1, A3 and A4 hold. The four findings of review 9 are fixed, and I checked some variants of each (below). A2 still has a gap: through a symlinked directory inside an include directory, a layer can compile a higher layer's headers, and `imce.build.layering` passes. That makes CLM-BUILD-LAYERS ("fails on ... an include directory ... in a higher layer's directories", with symbolic links resolved) say more than is true.

## How the reproductions were run

Each variant started as a copy of `cmake/fixtures/project` at `<scratch>/reviewer2/v_<name>`. I appended the changes shown, then ran:
```
cmake -S v_<name> -B b_<name> -G Ninja -DIMCE_CMAKE_DIR=<repo>/cmake -DCMAKE_CXX_COMPILER=g++-15
cmake --build b_<name>
ctest --test-dir b_<name>
```

## Findings

### 1. A symlinked directory under an include directory reaches kernels' headers, and the check passes (reproduced)

`_imce_upper_owner` resolves symbolic links in the include path itself, then compares path prefixes. It never looks at symbolic links *below* an include directory. Yet the compiler follows those links when it resolves `#include "<dir>/<file>"`.

Repro (`v_symdir`), appended to `foundation/CMakeLists.txt`:
```cmake
file(MAKE_DIRECTORY "${CMAKE_BINARY_DIR}/shim")
file(CREATE_LINK "${CMAKE_SOURCE_DIR}/kernels/include/imce/kernels"
     "${CMAKE_BINARY_DIR}/shim/k" SYMBOLIC)
target_include_directories(imce_foundation PRIVATE "${CMAKE_BINARY_DIR}/shim")
```
I also replaced `foundation/src/foundation.cc` with:
```cpp
// SPDX-License-Identifier: Apache-2.0
#include "k/kernels.h"
int FixtureFoundation() { return 0; }
```

Observed:
- The build succeeded.
- `ninja -t deps` for `foundation.cc.o` lists `.../b_symdir/shim/k/kernels.h`, which is kernels' header.
- ctest printed `imce.build.layering ... Passed` and `100% tests passed out of 5`.

A symbolic link placed inside foundation's own `include/` tree, pointing at `kernels/include`, works the same way. I suspect this one but did not run it separately.

This is not just the documented "#include directives are not read" limit. The CMake include directory is what gives foundation access to kernels' headers, and the claim and `build.json` say include directories are checked "symbolic links resolved".

Possible fixes:
- Scan each include directory in the closure for symbolic links that lead into a higher layer's directories.
- Or refuse any include directory inside the project that is not under a root of the same or a lower layer, together with a symbolic-link scan.

Either fix needs a failing fixture.

### 2. A build-time copy of a higher layer's source passes the check (reproduced)

The check reads `sources`, `includes` and command fragments from the codemodel. Custom commands, and what a generated source is made from, are invisible to it.

Repro (`v_copysrc`), appended to `foundation/CMakeLists.txt`:
```cmake
set(_k "${CMAKE_SOURCE_DIR}/kernels/src/kernels.cc")
add_custom_command(OUTPUT "${CMAKE_CURRENT_BINARY_DIR}/k.cc"
  COMMAND "${CMAKE_COMMAND}" -E copy "${_k}" "${CMAKE_CURRENT_BINARY_DIR}/k.cc"
  DEPENDS "${_k}")
target_sources(imce_foundation PRIVATE "${CMAKE_CURRENT_BINARY_DIR}/k.cc")
```
I also changed `foundation.cc` so that `FixtureFoundation()` calls `FixtureKernels()`, and added a module `foundation/clock2` whose test calls `FixtureFoundation()`.

Observed:
- The build succeeded.
- `ar t foundation/libimce_foundation.a` lists `k.cc.o`.
- `imce.build.layering ... Passed` and `100% tests passed out of 6`.

Foundation now compiles kernels' source, and rebuilds whenever `kernels/src/kernels.cc` changes.

The same trick with kernels' *object* (`kernels.cc.o`) does not work: Ninja reports a dependency cycle, so I am not counting it.

This route is the same kind of thing as the excluded `#include` route. However, the claim and `build.json` name only `#include` directives as unchecked. Either state the limit (custom commands and generated sources are not inspected), or refuse generated sources in a layer's closure outside the umbrella.

### 3. Link flags that CMake generates for ordinary settings fail the check (reproduced; makes a valid project fail)

The only documented refusal is precompiled headers. Each of the following is a standard CMake mechanism, and each fails `imce.build.layering` on the plain fixture:

- **PIE** (`v_pie2`): `set(CMAKE_POSITION_INDEPENDENT_CODE ON)` plus `include(CheckPIESupported)` and `check_pie_supported()` before `include(ImceBuild)`. This is CMake's documented way to get PIE under CMP0083.
  - Fails with `Layer foundation: imce_foundation_link has the raw argument '-pie', which is not on the allowlist`, and the same for `imce_kernels_link`.
  - Without `check_pie_supported()`, the check passes.
- **Linker type** (`v_linkertype`): `set(CMAKE_LINKER_TYPE BFD)`.
  - Fails with `imce_kernels_link has the raw argument '-fuse-ld=bfd'`, and likewise for the consumer probes.
- **Whole archive** (`v_wholearchive`): a same-layer helper `foundation_reg` (source in `foundation/reg/src`) linked as `$<LINK_LIBRARY:WHOLE_ARCHIVE,foundation_reg>`.
  - Fails with `'-Wl,--push-state,--whole-archive'` and `'-Wl,--pop-state'`.

These flags cannot name a higher layer. Either allow them (`-pie`, `-fuse-ld=<bfd|lld|gold|mold>`, and CMake's whole-archive wrappers around an allowed artifact), or list them next to precompiled headers as deliberately refused in `build.json` and CLM-BUILD-LAYERS. This is lower severity than findings 1 and 2.

### Note on CI evidence (not a separate defect)

EVD-BUILD-CI-9 is still the only hosted-CI record. It is bound to commit `9dc3a32`, whose tested `cmake` hash is `8c3e15...`. The current check and fixture set have never run in CI. CLM-BUILD-CHECKS describes what the workflow runs, and `.github/workflows/build.yml` is unchanged, so the claim is not overstated. CI should still run on the final tree.

## What I verified

- **A1:**
  - Ran `CXX=g++-15 cmake --preset cpu-debug -B <scratch>`, then `cmake --build` and `ctest`. 62/62 passed (GNU 15.2.0).
  - Ran the same with `CXX=clang++-21`. 62/62 passed (Clang 21.1.8).
  - The `-11` evidence logs (`a1-*-11.log`, `release-*-11.log`) show the same compilers and 62/62. `layering-cmake-3.25-11.log` shows 34/34.
  - `tools/imce-os validate` reports OK, and `claim stale` reports 0 stale. The evidence's tested inputs are therefore those of the current working tree.
- **Fixes from review 9:**
  - The fixtures ARTIFACT_PATH, ARCHIVE_OBJECT, BRIDGE, FOREIGN_SOURCE and PCH fail with their stated diagnostics, and IPO passes. All are part of the 62.
  - These extra variants are also caught:
    - `STATIC_LIBRARY_FLAGS` naming kernels' object (raw argument).
    - `CMAKE_STATIC_LINKER_FLAGS` naming it (raw argument).
    - `$<TARGET_OBJECTS:kobj>` of a top-level object library built from `kernels/src/kernels.cc` (reported as "kobj has the source").
    - Linking `imce_kernels_object_consumer` (refused by CMake as a cycle).
  - A shared same-layer helper and `Threads::Threads` with `THREADS_PREFER_PTHREAD_FLAG` both pass correctly.
- **Artifact allowance:** I read `_imce_library_allowed`. Higher-layer artifacts and helpers outside the closure are refused. Paths that are not artifacts but lie inside the project, including paths through symbolic links, are refused.
- **A3:** All format, tidy, SPDX and -Werror fixture tests, and the -Werror control, ran and passed in both builds. ImceExpect requires the fixture file to exist and the output to match the check's diagnostic.
- **A4:** All 11 files in `cmake/asc` pass `sha256sum -c ../asc.sha256` and are byte-identical to `git show 8a7dcba:<file>` in `../imce-refs/asc-cmake`. NOTICE names the source, commit, licence and destination.
- **Repository untouched:** the `git status` fingerprint was the same before and after. All builds were in `<scratch>/reviewer2/`.

VERDICT: return
