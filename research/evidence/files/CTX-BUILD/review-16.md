SUBJECT: ee00bedd4135498343a4a2f622a0e515f9109f830b048e8db5c0715694938c2b

# Independent review of CTX-BUILD (aaaf050..HEAD plus working tree)

Reviewer: claude-reviewer (a fresh agent given only the brief, the diff and AGENTS.md; it wrote none of the node). Local paths are shortened ($S = <scratch>/reviewer8, $V = a variant's source copy).

**Result: return.** A1, A3 and A4 hold, and the fixes for review 15 work. A2 still fails on one route that the claim says is checked: the compile and link sysroot. CMake records it in the codemodel, but the check never reads it.

Software: CMake 4.4.4, Ninja, g++-15. Each variant is a copy of `cmake/fixtures/project` at `$S/v/<name>`, built in `$S/b/<name>`, configured with `cmake -S $S/v/<name> -B $S/b/<name> -G Ninja -DIMCE_CMAKE_DIR=<repo>/cmake -DCMAKE_CXX_COMPILER=g++-15`.

## Findings

### 1. `CMAKE_SYSROOT` gives foundation kernels' headers and archive, and `imce.build.layering` passes (reproduced)

**What the claim says.**
- CLM-BUILD-LAYERS and build.json `checks.layering` say the test fails on "any raw compile, link or archive argument outside a flag allowlist".
- They say it fails on "a link library that is a higher layer's artifact".
- Their list of things not inspected names launchers and "rule variables (CMAKE_<LANG>_COMPILE_OBJECT and similar)". It does not name the sysroot.

**What CMake does.**
- `CMAKE_SYSROOT` is read per directory, and a cache value reaches every directory.
- CMake writes `--sysroot=<dir>` into every compile and link command of the affected targets.
- It records the value in the codemodel as `compileGroups[].sysroot.path` and `link.sysroot.path`.
- `ImceCheckLayering.cmake` never reads either field.

**What the sysroot gives the toolchain.** With `--sysroot=<dir>`:
- GCC searches `<dir>/usr/local/include` for headers.
- ld searches `<dir>/usr/local/lib` and similar for `-l<name>`. The check allows `-l<name>` as a "system library" whenever the name does not start with `imce`.

**Variant `sysroot-link`.**
1. Sysroot `$S/sr2`:
   - `usr/include -> /usr/include`, `usr/lib -> /usr/lib`, `lib -> /lib`, `lib64 -> /lib64`
   - `usr/local/include/imce -> $S/v/sysroot-link/kernels/include/imce`
   - `usr/local/lib/libk.a -> $S/b/sysroot-link/kernels/libimce_kernels.a`
2. Appended to `foundation/CMakeLists.txt` (the cache line also reaches the top-level probes):
   ```cmake
   set(CMAKE_SYSROOT "$S/sr2" CACHE PATH "" FORCE)
   set(CMAKE_SYSROOT "$S/sr2")
   target_link_libraries(imce_foundation INTERFACE -lk)
   ```
3. `foundation/src/foundation.cc`:
   `#include <imce/kernels/kernels.h>` and `int FixtureFoundation() { return FixtureKernels() - 1; }`
4. `foundation/probe/tests/probe_test.cc` now also checks `FixtureFoundation() == 0`.
5. Build: `cmake --build $S/b/sysroot-link --target imce_kernels`, then `cmake --build $S/b/sysroot-link`.

**Observed.**
- `rules.ninja` has `g++-15 --sysroot=$S/sr2 ...` in the compile and link rules.
- `build.ninja` has `LINK_LIBRARIES = foundation/libimce_foundation.a  -lk` for `imce_foundation_link` and the foundation tests.
- The codemodel of `imce_foundation_link` has `link.sysroot = {'path': '$S/sr2'}` and fragments `[('foundation/libimce_foundation.a','libraries'), ('-lk','libraries')]`.
- `nm -C foundation/probe/imce.foundation.probe.probe_test` shows `T FixtureKernels()`, which is kernels' code. `foundation.cc` uses kernels' header only for the declaration and does not define the function.
- `ctest`: `imce.build.layering ... Passed`, and `100% tests passed out of 5`.

**Variant `sysroot`.** Include route only, with `set(CMAKE_SYSROOT "$S/sr")` in `foundation/CMakeLists.txt`.
- `ninja -t deps foundation/CMakeFiles/imce_foundation.dir/src/foundation.cc.o` lists `$S/sr/usr/local/include/imce/kernels/kernels.h`. That path is a symbolic link to kernels' include root.
- `imce.build.layering` passes.

**Controls.**
- `CMAKE_CXX_STANDARD_INCLUDE_DIRECTORIES` set to kernels' include root is caught ("imce_foundation compiles with .../kernels/include").
- `CMAKE_CXX_STANDARD_LIBRARIES` set to kernels' archive is caught ("imce_foundation_link links its library ...").
- So the gap is specific to the sysroot fields.

**Fix.** Either refuse a non-empty `compileGroups[].sysroot` and `link.sysroot` in the inspected targets, or treat them as raw arguments outside the allowlist. Add a fixture for each. Alternatively, list the sysroot among what is not inspected. But then the "system -l<name>" allowance no longer means a system library.

### 2. An include directory whose meaning changes during the build passes (reproduced; this may only need the claim's wording changed)

The check reads the filesystem when ctest runs, after the build. A path that does not exist at that time counts as outside the project and is never scanned.

**Variant `toctou`.** Appended to `foundation/CMakeLists.txt`:
```cmake
add_custom_target(fixture_mklink COMMAND ln -sfn "$V/kernels/include" "$S/x/inc")
add_dependencies(imce_foundation fixture_mklink)
target_include_directories(imce_foundation PRIVATE "$S/x/inc")
add_custom_command(TARGET imce_foundation POST_BUILD COMMAND rm -f "$S/x/inc")
```
`foundation.cc` includes `"imce/kernels/kernels.h"`.

**Observed.**
- `ninja -t deps` shows `$S/x/inc/imce/kernels/kernels.h`, which is kernels' header.
- `$S/x` is empty after the build.
- `imce.build.layering` passes, and 5 of 5 tests pass.

**Why this falls between the claim's lines.** The route uses include directories, which are checked. The claim excludes "the inputs of custom commands", but not what custom commands or POST_BUILD steps do to the filesystem.

**Fix.** At least, refuse include directories and link-library paths that do not exist when the check runs. Fully closing the route needs the claim and build.json to state that the effects of custom commands and build steps are not inspected: a step can also swap a real directory for a link and back.

## What I verified

- **Review-15 fixes.**
  - In `ImceCheckLayering.cmake`, `_imce_require_shell_safe` covers every path through `_imce_real_path` (include directories, sources, roots, link targets, glob entries) and every split raw token. Only `$ORIGIN` in `-Wl,-rpath[-link],` tokens is excepted.
  - Raw fragments with `\` or `` ` `` (other than `\$ORIGIN`) are refused.
  - `-DX=\$ORIGIN` and `$ORIGINx` are still refused.
  - The fixtures GLOB_SYSTEM_INCLUDE, GLOB_LIBRARY and BACKQUOTE_LIBRARY fail with the check's own "holds a character the shell may expand" or "holds '\' or '`'" diagnostics. So do BACKSLASH_LINK, BACKSLASH_LIBRARY and UNREADABLE_DIRECTORY. I read the `ctest -V` output.
  - The unreadable-directory cleanup restored `shim/h` to `drwx--x--x`.
- **A1.** `CXX=g++-15` and `CXX=clang++-21`: `cmake --preset cpu-debug -B <scratch>`, then build, then ctest. 78/78 passed with each compiler (GNU 15.2.0, Clang 21.1.8), with no skips.
- **Evidence.**
  - The `-17` logs show the right compiler identification and 78/78 for debug and release with both compilers. The CMake 3.25.2 log is present.
  - `tools/imce-os validate` reports OK, and `claim stale` reports 0 stale of 7 claims.
- **A3.** CI runs on `ubuntu-26.04` with a matrix of `cpu-debug` and `cpu-release`, for both compilers through CXX. The format, tidy, SPDX and -Werror fixtures and the -Werror control are in the passing suite.
- **A4.** `imce.build.vendored` passes, and NOTICE attributes asc-cmake for `cmake/asc`.
- **Repository.** I wrote nothing inside the repository. All builds and variants are in `$S`, and permissions there are restored. One change appeared that is not mine: `git status` shows `.claude/settings.json` modified at 18:49 during this session (33 lines removed). I did not touch it, and it is outside this node. It is worth checking who changed it.

VERDICT: return
