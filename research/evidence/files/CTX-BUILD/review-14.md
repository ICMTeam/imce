SUBJECT: cbc7aa1adae185a9d77597c83ee74fb66c35be82eb17331c5dedb4374a9a61e4

# Independent review of CTX-BUILD (aaaf050..HEAD plus working tree)

Reviewer: claude-reviewer (a fresh agent given only the brief, the diff and AGENTS.md; it wrote none of the node). Local paths are shortened to <repo> and <scratch>.

**Result: return.** A1, A3 and A4 hold, and the fixes for review 13 work for the cases review 13 tested. A2 still does not hold.

`ImceCheckLayering.cmake` still mishandles paths in two ways:
- It splits paths into CMake lists by replacing `/` with `;`, and a backslash before that `;` escapes it.
- It does not notice directories it cannot list.

Both let foundation reach kernels while `imce.build.layering` passes. Both go through routes that CLM-BUILD-LAYERS and build.json say are checked: symbolic links below include directories, and link libraries named by a path. Neither needs a limitation the claim lists, and neither needs hand-edited generated files.

**Setup.** Scratch directory: `<scratch>/reviewer6`, abbreviated `<scratch>` below.
- Each variant is a copy of `cmake/fixtures/project` at `<scratch>/v/<name>`, with the snippet shown appended to its top-level CMakeLists.txt.
- Configure: `cmake -S <scratch>/v/<name> -B <scratch>/b/<name> -G Ninja -DIMCE_CMAKE_DIR=<repo>/cmake -DCMAKE_CXX_COMPILER=g++-15`.
- Then `cmake --build <scratch>/b/<name>` and `ctest --test-dir <scratch>/b/<name>`.
- CMake version: 4.4.4.

## Findings

### 1. A backslash in a path changes how `_imce_real_path` splits it. A symbolic link into kernels or kernels' archive then resolves to a different path and passes (reproduced)

**Cause.** `_imce_real_path` does `string(REPLACE "/" ";" ...)` and then uses list operations (`list(PREPEND _rest ${_target})`, `list(POP_FRONT)`).
- A component ending in `\`, such as the directory `d\`, becomes `d\;lnk`. CMake reads that as an escaped `;`, so `d\` and the next component merge into one element.
- `list(PREPEND)` then re-splits that element without the backslash.
- The result is a "real path" that does not exist (`.../other/d/lnk`). It lies in no layer and is not a directory, so the walk drops it.
- `_imce_require_safe` refuses only `[`, `]` and `;`, not `\`. Backslashes are legal in Linux file names.

**1a. Symbolic link below an include directory (variant `bs`).**
```cmake
execute_process(COMMAND mkdir -p "${CMAKE_BINARY_DIR}/other/d\\" "${CMAKE_BINARY_DIR}/shim")
execute_process(COMMAND ln -sfn "${CMAKE_CURRENT_SOURCE_DIR}/kernels/include/imce/kernels"
     "${CMAKE_BINARY_DIR}/other/d\\/lnk")
execute_process(COMMAND ln -sfn "${CMAKE_BINARY_DIR}/other/d\\/lnk" "${CMAKE_BINARY_DIR}/shim/k")
target_include_directories(imce_foundation PRIVATE "${CMAKE_BINARY_DIR}/shim")
```
`foundation/src/foundation.cc` contains `#include "k/kernels.h"`.
- Observed: the build succeeds.
- `ninja -t deps` lists `<scratch>/b/bs/shim/k/kernels.h` and `.../kernels/include/imce/kernels/kernels.h`.
- `ctest -R imce.build.layering` reports `100% tests passed out of 1`.
- Control `bsctl`: the same with `d` instead of `d\`. It fails with `Layer foundation links upward to imce_kernels (imce_foundation compiles with .../bsctl/shim, whose link .../bsctl/shim/k leads there)`.
- (`file(MAKE_DIRECTORY)` and `file(CREATE_LINK)` turn `\` into `/`, hence `execute_process`.)

**1b. Link library given as a path (variant `bslib`, the same route as review 13 finding 2d).**
Outside the project:
- `mkdir "<scratch>/outside/x\"`
- `ln -s <scratch>/b/bslib/kernels/libimce_kernels.a "<scratch>/outside/x\/libk.a"`

In the project:
- Appended: `target_link_libraries(imce_foundation INTERFACE "<scratch>/outside/x\\/libk.a")`.
- foundation.cc defines `FixtureFoundation()` to call `FixtureKernels()`.
- A use module `foundation/use` (with `imce_add_module()`) has `use_test.cc` calling `FixtureFoundation()`.
- Build `--target imce_kernels` first, then everything.

Observed:
- `imce.build.layering ... Passed`, 6/6 tests passed.
- The use test's link command is `... foundation/libimce_foundation.a "<scratch>/outside/x\\/libk.a"`, which is kernels' archive.
- Control `bslibctl`: the same through `outside/y/libk.a`. It is refused: `imce_foundation_link has the raw argument '.../outside/y/libk.a', which is not on the allowlist` (and the same for the other probes).

**Fix:** refuse `\` in `_imce_require_safe` (in paths, link targets, glob entries and tokens), or resolve paths without CMake lists. Add a fixture for each case.

### 2. A directory below an include directory that can be searched but not listed hides a symbolic link into kernels (reproduced)

**Cause.** `_imce_upper_link` finds links with `file(GLOB_RECURSE ...)`. The glob silently skips a directory that it cannot read. The compiler needs only search (x) permission to resolve `#include "h/k/kernels.h"`.

**Variant `noread`:**
```cmake
execute_process(COMMAND chmod u+rwx "${CMAKE_BINARY_DIR}/shim/h" ERROR_QUIET)
execute_process(COMMAND mkdir -p "${CMAKE_BINARY_DIR}/shim/h")
execute_process(COMMAND ln -sfn "${CMAKE_CURRENT_SOURCE_DIR}/kernels/include/imce/kernels"
     "${CMAKE_BINARY_DIR}/shim/h/k")
execute_process(COMMAND chmod 0311 "${CMAKE_BINARY_DIR}/shim/h")
target_include_directories(imce_foundation PRIVATE "${CMAKE_BINARY_DIR}/shim")
```
foundation.cc contains `#include "h/k/kernels.h"`.
- Observed: `shim/h` has mode `d-wx--x--x`, and the build succeeds.
- `ninja -t deps` lists `<scratch>/b/noread/shim/h/k/kernels.h` and kernels' `kernels.h`.
- `imce.build.layering` reports `100% tests passed out of 1`.
- Control: the readable version is caught, as in `bsctl` and the `.k` test below.

**Fix:** refuse (fail closed) any directory the walk reaches that it cannot list, for example by testing read permission on each directory entry it descends into.

CLM-BUILD-LAYERS ("fails on ... an include directory from which symbolic links lead into them, a link library that is a higher layer's artifact"; "any name, path ... that holds '[', ']' or ';' are refused") and build.json `checks.layering` therefore still claim more than the check enforces. The fixture set has no backslash case and no unreadable-directory case.

## What I verified

- **Review-13 fixes hold.** I re-ran three of review 13's cases:
  - The `z-NOTFOUND` closure case is caught (`imce_foundation_link depends on it`).
  - The `shim/k-NOTFOUND` link is caught.
  - A link named `k;` is refused (`a name below .../shim ';' holds ...`).
  - A hidden link `shim/.k` into kernels is caught.
  - The new fixtures (SYMLINK_BRACKET, SYMLINK_SEMICOLON, BRACKET_ARGUMENT, NOTFOUND_CLOSURE, NOTFOUND_LINK) require the check's own diagnostics.
- **A1:** `cmake --preset cpu-debug -B <scratch>/gcc|clang`, `cmake --build`, `ctest`.
  - GNU 15.2.0: 71/71 passed. Clang 21.1.8: 71/71 passed. No skips.
  - The `-15` evidence logs show the same compilers, 71/71, and 43/43 for CMake 3.25.
- **Repository state:** `tools/imce-os validate` reports OK, and `claim stale` reports 0 of 7.
- **A3:** the format, tidy, SPDX and -Werror fixtures pass in both builds, and their regexes require each check's own diagnostic.
- **A4:** `cmake/asc` matches `asc.sha256` (0 mismatches), and NOTICE attributes asc-cmake.
- **Not counted as defects:** a hard link or a copy of kernels' archive outside the project. These fall under the listed limitation "contents of link libraries outside the project".
- **Repository untouched:** the `git status --porcelain` fingerprint was the same before and after. All builds were in scratch.

VERDICT: return
