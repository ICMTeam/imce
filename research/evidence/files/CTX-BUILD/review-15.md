SUBJECT: c8aefcf5434a42c0ebee87e4099afa0b1879d2c153800b8d9a2b018eacf51ef8

# Independent review of CTX-BUILD (aaaf050..HEAD plus working tree)

Reviewer: claude-reviewer (a fresh agent given only the brief, the diff and AGENTS.md; it wrote none of the node). Local paths are shortened to <repo> and <scratch> ($S below is <scratch>/reviewer7).

**Result: return.** A1, A3 and A4 hold. The fixes for review 14 work: the backslash refusal and the unreadable-directory refusal behave as described. A2 still does not hold.

`ImceCheckLayering.cmake` reads each path and raw argument literally. It splits fragments with `separate_arguments(UNIX_COMMAND)`, and keeps a missing path component "as written". But Ninja runs every compile and link command through `/bin/sh -c`. For words that CMake leaves unquoted, the shell expands glob characters (`?`, `*`) and command substitution (backquotes). The check never refuses these characters.

So a path or token that names nothing to the check can expand, at build time, to a higher layer's include root or archive. A nonexistent path counts as outside the project, so the check allows it. Both routes below go through things CLM-BUILD-LAYERS and build.json say are checked: include directories, and link libraries that are a higher layer's artifact. Neither needs a limitation the claim lists, and neither needs hand-edited generated files.

**Setup.** Scratch directory: `$S`.
- Each variant is a copy of `cmake/fixtures/project` in `$S/v/<name>`.
- Configure: `cmake -S $S/v/<name> -B $S/b/<name> -G Ninja -DIMCE_CMAKE_DIR=<repo>/cmake -DCMAKE_CXX_COMPILER=g++-15`.
- Then `cmake --build` and `ctest`.
- CMake 4.4.4.

## Findings

### 1. A glob character in a SYSTEM include directory reaches kernels' headers, and the check passes (reproduced)

Variant `incg` (copy at `$S/v/incg`):
- Appended to the top-level CMakeLists.txt:
  `target_include_directories(imce_foundation SYSTEM PRIVATE "$S/v/inc?/kernels/include")`
- `foundation/src/foundation.cc` gets `#include "imce/kernels/kernels.h"`.

What happens:
- CMake writes `-isystem $S/v/inc?/kernels/include` as a separate, unquoted word. The shell expands `inc?` to `incg`, which is kernels' include root.
- The check calls `_imce_real_path`, which keeps the missing component `inc?` literally. That path lies in no layer's directories, and `_imce_upper_link` skips it because it is not a directory.

Observed:
- The build succeeds.
- `ninja -t deps foundation/CMakeFiles/imce_foundation.dir/src/foundation.cc.o` lists `$S/v/incg/kernels/include/imce/kernels/kernels.h`.
- `ctest`: `imce.build.layering ... Passed`, `100% tests passed out of 5`.

Control: without SYSTEM, the path is written as the single word `-I.../inc?/...`, which does not glob-match anything, so the compile fails.

### 2. A link library hidden behind a glob or a backquote command substitution links kernels' archive, and the check passes (reproduced)

In both variants:
- `foundation.cc` defines `FixtureFoundation()` to call `FixtureKernels()`.
- `foundation/probe/tests/probe_test.cc` calls `FixtureFoundation()`.

CMake passes a `target_link_libraries` item that starts with `-` to the link line verbatim, so it reaches the shell unquoted.

**2a. Glob (variant `glob`).** Appended:
```cmake
target_link_libraries(imce_foundation INTERFACE
  "-Wl,--as-needed $S/b/gl?b/kernels/libimce_kernels.a")
```
- `--as-needed` is on the linker-switch list.
- The check treats the path as absolute and nonexistent, hence outside the project, hence allowed. The shell expands it to this build's own kernels archive.
- Steps: `cmake --build $S/b/glob --target imce_kernels`, then `cmake --build $S/b/glob`.
- Observed: all 5 tests pass, including `imce.build.layering`. `nm -C foundation/probe/imce.foundation.probe.probe_test` shows `T FixtureKernels()`.

**2b. Backquotes (variant `pwd`).** Appended:
```cmake
target_link_libraries(imce_foundation INTERFACE
  "-Wl,--push-state /`pwd`/kernels/libimce_kernels.a -Wl,--pop-state")
```
- `separate_arguments` keeps `` /`pwd`/kernels/libimce_kernels.a `` as one token, which the check treats as an absolute path outside the project.
- The link command is `... foundation/libimce_foundation.a -Wl,--push-state /`pwd`/kernels/libimce_kernels.a -Wl,--pop-state`.
- Observed: `ImceCheckLayering: foundation;kernels link only downwards`, `100% tests passed out of 5`, and the probe test contains `T FixtureKernels()`.
- (`$PWD` and `$(...)` do not work here, because Ninja consumes the `$`. Backquotes are enough.)

`separate_arguments(UNIX_COMMAND)` also strips a backslash that `sh` would keep inside single or double quotes, for example `'/o/x\/libk.a'` becomes `/o/x/libk.a`. That is a further way the tokens the check inspects can differ from what the shell executes. I did not build a separate exploit for it.

**Fix.** Refuse shell-special characters in every path, link item and raw token the check inspects: at least `*`, `?`, `` ` ``, `$`, `~`, quotes, `\`, `{`, `}`. Alternatively, refuse link-library and include paths that do not exist when the check runs. Add a fixture for each, including the SYSTEM include case.

Until then, CLM-BUILD-LAYERS ("fails on ... an include directory ... in a higher layer's directories, ... a link library that is a higher layer's artifact") and build.json `checks.layering` claim more than the check enforces.

## What I verified

- **Review-14 fixes hold.**
  - `_imce_require_safe_path` refuses `\` in paths, link targets and glob entries.
  - `find ! -readable` refuses the `0311` directory.
  - The BACKSLASH_LINK, BACKSLASH_LIBRARY and UNREADABLE_DIRECTORY fixtures fail with the check's own diagnostics.
  - The cleanup test restored `shim/h` to `drwx--x--x`.
- **A1:** `cmake --preset cpu-debug` in scratch, then build and ctest.
  - GNU 15.2.0: 75/75 passed. Clang 21.1.8: 75/75 passed. No skips or Not Run.
- **Evidence:** the `-16` logs show the right compilers and 75/75 for debug and release with both compilers, plus 47/47 for CMake 3.25.2. `tools/imce-os validate` reports OK, and `claim stale` reports 0 of 7.
- **A3:** the format, tidy, SPDX and -Werror fail fixtures require each check's own diagnostic, there is a -Werror control, and CI runs both presets with both compilers.
- **A4:** `imce.build.vendored` passes, and NOTICE attributes asc-cmake.
- **Repository untouched:** the `git status --porcelain` fingerprint was the same before and after. All builds were in scratch, and no unreadable directories are left there.

VERDICT: return
