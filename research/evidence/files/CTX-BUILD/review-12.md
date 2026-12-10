SUBJECT: 43507741f8b5ba7b7cbac64c47bddbe2c09616ef51877ccd6ca85399cce32da8

# Independent review of CTX-BUILD (aaaf050..HEAD plus working tree)

Reviewer: claude-reviewer (a fresh agent given only the brief, the diff and AGENTS.md; it wrote none of the node). Recorded verbatim except that local paths are shortened to <repo> and <scratch>.

**Result: return.** A1, A3 and A4 hold. The three fixes for review 11 are in place for the cases their fixtures test. A2 does not hold: four ordinary CMake mechanisms let foundation reach kernels while `imce.build.layering` passes, and one class of valid project fails the check.

## How the reproductions were run

For each variant I copied `cmake/fixtures/project` to `<scratch>/reviewer4/v/<name>` and applied the change listed below. Then I ran:
```
cmake -S v/<name> -B b/<name> -G Ninja -DIMCE_CMAKE_DIR=<repo>/cmake -DCMAKE_CXX_COMPILER=g++-15
[cmake --build b/<name> --target imce_kernels]   # only where a variant links kernels' archive by path
cmake --build b/<name> && ctest --test-dir b/<name> --output-on-failure
```
CMake was 4.4.4. Some variants contain a "use module". That means `foundation/use/CMakeLists.txt` with `imce_add_module()`, plus `foundation/use/tests/use_test.cc` containing `int FixtureFoundation(); int main(){ return FixtureFoundation(); }`. Some variants also replace `foundation/src/foundation.cc` with `int FixtureKernels(); int FixtureFoundation(){ return FixtureKernels() - 1; }`. Together these force foundation's code to resolve a kernels symbol at link time.

## Findings

### 1. Compiler and linker launchers give a layer a higher layer's headers and libraries, and the check passes (reproduced)

`CXX_COMPILER_LAUNCHER` and `CXX_LINKER_LAUNCHER` are ordinary target properties. Their directory-scope initialisers are `CMAKE_CXX_COMPILER_LAUNCHER` and `CMAKE_CXX_LINKER_LAUNCHER`. They prefix the compile or link command, but they do not appear in `compileCommandFragments` or in the link fragments. `ImceCheckLayering.cmake` never reads them.

- **Variant `launcher`:** foundation.cc is `#include "imce/kernels/kernels.h"` plus the body above. Appended to the top-level CMakeLists.txt:
  ```cmake
  set_property(TARGET imce_foundation PROPERTY CXX_COMPILER_LAUNCHER
    env "CPATH=${CMAKE_CURRENT_SOURCE_DIR}/kernels/include")
  ```
  - Result: the build succeeds and `imce.build.layering ... Passed`, with 100% of 5 tests passing.
  - Control `ctrl`: the same source without the launcher fails with `fatal error: imce/kernels/kernels.h: No such file or directory`. So kernels' include root reaches imce_foundation only through the launcher.
- **Variant `llaunch`:** the same compile launcher, plus a use module. foundation/CMakeLists.txt gets this line before `imce_add_layer`:
  ```cmake
  set(CMAKE_CXX_LINKER_LAUNCHER sh -c "exec \"\$@\" ${CMAKE_BINARY_DIR}/kernels/libimce_kernels.a" x)
  ```
  - Result: `imce.foundation.use.use` links and passes because kernels' archive is appended to its link. `imce.build.layering` passes, with 6/6 tests passing.
- **Why it matters:** the claim and build.json say raw compile and link arguments are limited to the allowlist, and the script says "no spelling of -I, -L, -l, -Wl, @file or -T can carry a dependency past the check". A launcher is a raw prefix of exactly those commands.
- **Suspected, not tested:** rule-variable overrides such as `CMAKE_CXX_COMPILE_OBJECT` or `CMAKE_CXX_LINK_EXECUTABLE` set in a layer's directory have the same effect.
- **Fix:** either refuse a non-empty launcher on inspected targets, which can be read from the codemodel `launchers` field or from the cache and properties, or state the limitation in the claim and build.json.

### 2. A link library outside the project that is a GNU ld script links a higher layer's archive (reproduced)

build.json admits "absolute paths outside the project" as link libraries. GNU ld treats any input it cannot recognise as an object or archive as a linker script, so such a path can name any file. This is the `-T` the script says cannot pass.

- **Variant `ldscript`:** the body above in foundation.cc, plus a use module. Appended:
  ```cmake
  file(WRITE "<scratch>/outside/libdeps.a" "INPUT(${CMAKE_BINARY_DIR}/kernels/libimce_kernels.a)\n")
  target_link_libraries(imce_foundation INTERFACE "<scratch>/outside/libdeps.a")
  ```
- **Result:**
  - The build succeeds.
  - `imce.foundation.use.use` passes; FixtureKernels is resolved from kernels' archive through the script.
  - `imce.build.layering` passes, with 6/6 tests passing.
- **Why it matters:** the claim says the check fails on "a link library that is a higher layer's artifact". An `IMPORTED` target whose `IMPORTED_LOCATION` points at such a file behaves the same way.

### 3. The symbolic-link walk below include directories misses links when a path contains `[`/`]` or `;` (reproduced)

`_imce_upper_link` lists entries with `file(GLOB_RECURSE ... "${_real}/*")` and keeps them in a CMake list.

- **Brackets:** a directory name containing `[...]` is read as a glob character class, so the glob matches nothing.
- **Semicolons:** a link name containing `;` is split into list items, and `IS_SYMLINK` is false for each piece.

The two variants:
- **`sl_bracket`:**
  ```cmake
  file(MAKE_DIRECTORY "${CMAKE_BINARY_DIR}/shim[1]")
  file(CREATE_LINK "${CMAKE_CURRENT_SOURCE_DIR}/kernels/include/imce/kernels" "${CMAKE_BINARY_DIR}/shim[1]/k" SYMBOLIC)
  target_include_directories(imce_foundation PRIVATE "${CMAKE_BINARY_DIR}/shim[1]")
  ```
  foundation.cc does `#include "k/kernels.h"`.
- **`sl_semi`:** a link named `shim/k;z`, created with `execute_process(COMMAND ln -s ...)`; foundation.cc does `#include "k;z/kernels.h"`.

Result:
- Both build, and the depfile shows `.../shim[1]/k/kernels.h` and `.../shim/k;z/kernels.h` respectively.
- `imce.build.layering` passes in both.
- Control `sl_dot` (a link named `.k`) is correctly rejected.

This is the review-11 finding 2 class again: the claim says the check fails on "an include directory from which symbolic links lead into them". Fix: escape the path before globbing, or walk with a method that is safe for `[` and `;`, and reject names it cannot represent.

### 4. A usage requirement that depends on the consumer's name links upward for every real consumer, and the claim and build.json do not say this escapes (reproduced)

- **Variant `byname`:** the body above in foundation.cc, plus a use module. Appended:
  ```cmake
  set(_p imce_foundation_link imce_foundation_static_consumer imce_foundation_shared_consumer
         imce_foundation_module_consumer imce_foundation_object_consumer)
  list(JOIN _p "$<SEMICOLON>" _p)
  target_link_libraries(imce_foundation INTERFACE
    "$<$<NOT:$<IN_LIST:$<TARGET_PROPERTY:NAME>,${_p}>>:IMCE::kernels>")
  ```
- **Result:**
  - The use test's link line in build.ninja is `foundation/libimce_foundation.a kernels/libimce_kernels.a ...`, and the test passes.
  - `imce.build.layering` passes, with 6/6 tests passing.
- **What is documented and what is not:** the script header admits that consumer-dependent requirements are "evaluated only for these probes". The claim, however, states that the four targets "relate only downwards in CMake's target graph", and neither the claim nor build.json states this limit.
- **Why it matters:** the claim therefore says more than the check enforces. In the real target graph, imce_foundation does link IMCE::kernels for every non-probe consumer.
- **Fix:** add the limitation to the claim statement and build.json, as was done for precompiled headers and custom-command inputs. Alternatively, inspect real consumers too.

### 5. Valid projects fail on link flags that CMake generates (reproduced; lower severity)

- **Variant `origin`:** `set(CMAKE_BUILD_RPATH_USE_ORIGIN ON)` after `include(CTest)`. Appended: a same-layer shared helper `fixture_sh` with `LIBRARY_OUTPUT_DIRECTORY ${CMAKE_BINARY_DIR}/foundation/lib`, then `target_link_libraries(imce_foundation PUBLIC fixture_sh)`.
  - Result: the build succeeds, and the layering check fails with `imce_foundation_link has the raw argument '-Wl,-rpath,$$ORIGIN/foundation/lib', which is not on the allowlist`. The same error appears for 5 more probes.
- **Variant `wae`:** `set(CMAKE_LINK_WARNING_AS_ERROR ON)`.
  - Result: the check fails with `'-Wl,--fatal-warnings' ... not on the allowlist` on every linking probe. `CMAKE_COMPILE_WARNING_AS_ERROR` alone passes.

Both flags are produced by standard CMake properties, not written by the user, and neither names an input. build.json's rpath rule ("each directory absolute") does technically exclude `$ORIGIN`. But neither case is listed as unsupported the way precompiled headers are. This is the same class as review-11 finding 3. Fix: admit them, or document them as refused.

## What I verified

- **Review-11 fixes:**
  - `-Wl,-rpath(-link)?,` now accepts only a single operand with no further comma; the RPATH_COMMA fixture fails with the expected diagnostic.
  - The symlink walk follows chains of links; the SYMLINK_CHAIN fixture fails as expected, apart from finding 3.
  - CMake-generated `-rpath-link` passes; the GENERATED_LINK_FLAGS control passes.
- **Other evasions that are correctly rejected:**
  - `$<TARGET_OBJECTS:>` of a helper object library that compiles kernels' source.
  - An imported object library naming kernels' object file.
  - `CMAKE_CXX_STANDARD_INCLUDE_DIRECTORIES` and `CMAKE_CXX_STANDARD_LIBRARIES` pointing into kernels.
  - A dot-named link below an include directory.
- **A1:** in scratch I ran `CXX=g++-15` and then `CXX=clang++-21` with `cmake --preset cpu-debug -B <scratch>`, `cmake --build` and `ctest`.
  - GNU 15.2.0: 66/66 passed. Clang 21.1.8: 66/66 passed. No unexpected skips.
  - The evidence logs `a1-*-13.log`, `release-*-13.log` and `layering-cmake-3.25-13.log` show the stated compilers and versions with 66/66, and 38/38 for CMake 3.25.2.
  - `tools/imce-os validate` reports OK, and `claim stale` reports 0 stale of 7 claims.
- **A3:** the format, tidy (including the header case), SPDX, -Werror and -Werror control fixtures exist, and their regexes require each check's own diagnostic. All passed in both builds.
  - build.yml runs both presets with both compilers.
  - The hosted CI record EVD-BUILD-CI-9 is bound to 9dc3a32, which predates the uncommitted check rewrite. Local runs cover the current tree.
- **A4:** all 11 files in `cmake/asc` match `asc.sha256`, and NOTICE attributes asc-cmake at 8a7dcba under Apache-2.0.
- **Repository untouched:** the `git status --porcelain` fingerprint was the same before and after (6b77ce21...). All builds were under `<scratch>/reviewer4/`.

VERDICT: return
