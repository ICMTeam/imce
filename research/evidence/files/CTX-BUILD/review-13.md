SUBJECT: fe6f483a802f8a3bc56c5dbebeedf84d2aae6d1b1241a9e92f962302657ed8f8

# Independent review of CTX-BUILD (aaaf050..HEAD plus working tree)

Reviewer: claude-reviewer (a fresh agent given only the brief, the diff and AGENTS.md; it wrote none of the node). Local paths are shortened to <repo> and <scratch>.

**Result: return.** A1, A3 and A4 hold. The review-12 fixes hold for the exact cases that their fixtures test. A2 does not hold. `ImceCheckLayering.cmake` treats file names and target names as CMake list and boolean values without guarding them. As a result, routes the claim says are checked (dependencies, include directories and the symbolic links below them, raw compile arguments, and link libraries) can reach kernels from foundation while `imce.build.layering` passes. Two root causes, each reproduced several ways, are described below.

## How the reproductions were run

Scratch directory: `<scratch>/reviewer5`.

- Each variant is a copy of `cmake/fixtures/project` at `v/<name>`, with the snippet shown appended to its top-level `CMakeLists.txt`.
- Configure: `cmake -S v/<name> -B b/<name> -G Ninja -DIMCE_CMAKE_DIR=<repo>/cmake -DCMAKE_CXX_COMPILER=g++-15`. Then `cmake --build`, then `ctest`. Variants that name kernels' archive by path build `--target imce_kernels` first.
- CMake version: 4.4.4.
- "Kernels body" means `foundation/src/foundation.cc` calls `FixtureKernels()`.
- "Use module" means `foundation/use/CMakeLists.txt` contains `imce_add_module()`, and `foundation/use/tests/use_test.cc` calls `FixtureFoundation()`. Its link therefore needs kernels' code.

## Findings

### 1. A value ending in `-NOTFOUND` is read as false by `while(_queue)` and `if(_found)`, which switches off the closure walk and the symbolic-link walk (reproduced)

CMake's `if(<var>)` and `while(<var>)` are false when the variable's value ends in `-NOTFOUND`, including when the value is a list. This affects three places in the script.

**1a. Closure walk truncated: the probes are never inspected.** The closure walk ends with `while(_queue)`. Appended to the fixture:
```cmake
add_custom_target(z-NOTFOUND)
add_dependencies(imce_foundation z-NOTFOUND)
target_link_libraries(imce_foundation INTERFACE IMCE::kernels)
```
(plus the kernels body and a use module)
- When the walk pops `imce_foundation` and appends `z-NOTFOUND`, the queue string ends in `-NOTFOUND`. The loop stops before reaching `imce_foundation_link` and the four consumer probes.
- Result: `imce.build.layering ... Passed`, 6/6 tests pass, and `imce.foundation.use.use` links `foundation/libimce_foundation.a kernels/libimce_kernels.a`.
- Control: the same project without the two `z-NOTFOUND` lines fails with `Layer foundation links upward to imce_kernels (imce_foundation_object_consumer compiles with .../kernels/include)`.
- This defeats the INTERFACE fixture and every consumer-probe fixture with one extra line.

**1b. The symbolic-link walk stops early.** The walk loops on `while(_queue AND NOT _result)`. Appended: the SYMLINK_CHAIN fixture, which is caught on its own (`shim/a -> mid`, `mid/k -> kernels/include/imce/kernels`), plus:
```cmake
file(CREATE_LINK /usr/share/doc "${CMAKE_BINARY_DIR}/shim/z-NOTFOUND" SYMBOLIC)
```
foundation.cc does `#include "a/k/kernels.h"`.
- Result: the build succeeds, the depfile shows `.../shim/a/k/kernels.h`, and layering passes 5/5.
- Control: without the `z-NOTFOUND` link it fails with `...whose link .../mid/k leads there`.

**1c. A direct link is found but not reported.** The caller tests `if(_found)`, and `_found` is `kernels;<link path>`. Appended:
```cmake
file(CREATE_LINK ".../kernels/include/imce/kernels" "${CMAKE_BINARY_DIR}/shim/k-NOTFOUND" SYMBOLIC)
```
plus `target_include_directories(imce_foundation PRIVATE ${CMAKE_BINARY_DIR}/shim)`, with foundation.cc doing `#include "k-NOTFOUND/kernels.h"`.
- Result: the depfile shows `shim/k-NOTFOUND/kernels.h`, and layering passes.
- This is the SYMLINK_BELOW fixture with the link renamed.

**Fix:** test lists with `list(LENGTH ...)` and strings with `NOT x STREQUAL ""`, never with `if(<var>)`.

### 2. An unbalanced `[` stops CMake's list splitting, which hides raw arguments, link entries and path components (reproduced)

CMake does not split a list at a `;` that lies inside `[...]`. With an unbalanced `[`, everything up to the next `]` becomes one element. The new bracket escape fixes globbing but not list handling.

**2a. Raw compile allowlist bypassed.** Appended:
```cmake
target_compile_options(imce_foundation PRIVATE
  "SHELL:-DX=[ -I${CMAKE_CURRENT_SOURCE_DIR}/kernels/include")
```
foundation.cc does `#include "imce/kernels/kernels.h"`.
- `separate_arguments` gives `-DX=[;-I...`. That is one element, and it matches the `-D...(=.*)?` allowlist pattern.
- Result: FLAGS are `... -DX=[ -I<src>/kernels/include`, the depfile shows kernels.h, and layering passes 5/5.
- Control: without `-DX=[` it fails with `imce_foundation has the raw argument '-I.../kernels/include'`.
- Link options are not affected, because the codemodel gives each option its own fragment; I tested this and that variant was rejected. Compile options share one fragment, so they are affected.

**2b. Symbolic-link walk misses links.** Appended:
```cmake
file(MAKE_DIRECTORY "${CMAKE_BINARY_DIR}/shim/a[")
file(CREATE_LINK ".../kernels/include/imce/kernels" "${CMAKE_BINARY_DIR}/shim/k" SYMBOLIC)
```
plus the `shim` include directory, with `#include "k/kernels.h"`.
- The `GLOB_RECURSE` result `.../a[;.../k` is one element, so `IS_SYMLINK` is never called on `.../k`.
- Result: layering passes; the depfile shows `shim/k/kernels.h`.
- Control: the SYMLINK_BELOW fixture, which fails as expected.

**2c. Include directory resolved wrongly.** `_imce_real_path` splits on `/` into a list. Appended:
```cmake
file(MAKE_DIRECTORY "${CMAKE_BINARY_DIR}/x[")
file(CREATE_LINK ".../kernels/include" "${CMAKE_BINARY_DIR}/x[/lnk" SYMBOLIC)
target_include_directories(imce_foundation PUBLIC "${CMAKE_BINARY_DIR}/x[/lnk")
```
- Result: layering passes; the depfile shows `x[/lnk/imce/kernels/kernels.h`.
- Control: with `x` instead of `x[`, it fails on every consumer probe (`compiles with .../x/lnk`).

**2d. Link library resolved wrongly.** Appended, plus the kernels body and a use module:
```cmake
file(CREATE_LINK "${CMAKE_BINARY_DIR}/kernels/libimce_kernels.a" "<scratch>/outside/ImceBuildFixture/x[/libk.a" SYMBOLIC)
target_link_libraries(imce_foundation INTERFACE "<scratch>/outside/ImceBuildFixture/x[/libk.a")
```
- The path is a symbolic link to kernels' archive. The check normally resolves such links, so this is not the "contents of outside libraries" limitation.
- Result: the use test links kernels' archive through the link and passes; layering passes 6/6.
- Control: with `x` instead of `x[`, it is refused (`raw argument '.../outside/..._ctrl/x/libk.a'`).

**Fix:** refuse any path or token containing `[` or `]`, as is already done for `;`. Alternatively, handle names without CMake lists.

None of these routes fall under the limitations the claim lists:
- They need no launcher, rule variable, custom-command input, external linker script or consumer-dependent requirement.
- They need no hand edits to generated files.
- They use `target_link_libraries` or `add_dependencies`, `target_include_directories`, symbolic links below include directories, raw compile arguments, and link libraries. CLM-BUILD-LAYERS and build.json say the check catches each of these.

So CLM-BUILD-LAYERS ("fails on ... ") and the build.json `checks.layering` text say more than the check enforces, and A2's "link only downwards" is not reliably enforced. The fixture set has no case with `-NOTFOUND` names or an unbalanced `[`.

## What I verified

- **Review-12 changes:**
  - Brackets inside a single directory name (SYMLINK_BRACKET) are now escaped. I tested glob escaping of `[]`, `*`, `?`, `$`, `(`, `+` and `.` directly.
  - A `;` in the middle or at the end of a link name is refused (`k;z`, and `k;`, which I tested).
  - `$ORIGIN` rpaths and `-Wl,--fatal-warnings` pass, via the GENERATED_LINK_FLAGS control.
  - Launchers, rule variables, linker scripts outside the project and consumer-dependent requirements are now stated as not inspected, in the claim, in build.json and in the script header.
- **Other evasions, correctly rejected:**
  - A precompiled kernels header: rejected as `-include` / `c++-header` raw arguments.
  - Link options split across fragments.
  - The bracketed outside library and bracketed include directory when spelled without `[`.
- **A probe as a dependency:** making foundation depend on a kernels probe target (`$<TARGET_OBJECTS:imce_kernels_object_consumer>`) is prevented by CMake's cycle check.
- **A1:** in scratch, `CXX=g++-15` and `CXX=clang++-21` with `cmake --preset cpu-debug -B <scratch>`, `cmake --build` and `ctest`.
  - GNU 15.2.0: 68/68 passed. Clang 21.1.8: 68/68 passed. No skips.
  - The `-14` evidence logs show the stated compilers and 68/68, and 40/40 for CMake 3.25.
  - `tools/imce-os validate` reports OK; `claim stale` reports 0 of 7.
- **A3:** the format, tidy, SPDX, -Werror and -Werror control fixtures exist, and their regexes require each check's own diagnostic. All passed in both builds.
- **A4:** all 11 files in `cmake/asc` match `asc.sha256`, and NOTICE attributes asc-cmake at 8a7dcba.
- **Repository untouched:** the `git status --porcelain` fingerprint (19922ec9...) was the same before and after. All builds were in scratch.

VERDICT: return
