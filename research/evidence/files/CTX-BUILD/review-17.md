SUBJECT: fb191cbed2074042fe585d8bb3ed9547b901dbb83363452ee648b8da4a08480f

# Independent review of CTX-BUILD (aaaf050..c2004cc)

Reviewer: claude-reviewer (a fresh agent given only the brief, the diff and AGENTS.md; it wrote none of the node). Local paths are shortened to <repo> and <scratch>.

## Findings

### 1. A lower layer can load and run a higher layer's shared library at run time through an rpath the check allows. Reproduced; the check passes.

`_imce_library_allowed` (cmake/ImceCheckLayering.cmake lines 425-446) accepts any `-Wl,-rpath,<dirs>` link item on two conditions:
- every directory starting with `$ORIGIN` is accepted with no further test (`continue`, line 431-433);
- an absolute directory inside the project is accepted if it holds the artifact of *any* target, including a higher layer's target (lines 436-445).

So a layer can put a higher layer's build directory on the run path of everything it gives its consumers. Any library they need whose soname matches a library that layer builds is then loaded from the higher layer. That library can be a system `-l<name>`, which the check allows, or a same-layer helper. The higher layer's code then runs inside the lower layer's link probe and tests.

The rpath is a raw link argument that the check reads and admits, so this goes through a route the claim says is checked. CLM-BUILD-LAYERS says raw link arguments are limited to "a flag allowlist that cannot name a file, directory or library". This argument names a directory, which is a higher layer's build tree. build.json allows rpath directories "holding a target's artifact" but does not say the artifact may belong to a higher layer. None of the listed limits covers this: the library that gets loaded is inside the project, and the rpath is recorded in the target graph.

Reproduction: copy `cmake/fixtures/project` to `<scratch>/reviewer9/x-origin/src`, then make these changes in the copy:
- `kernels/kz.cc`: `extern "C" const char* zlibVersion() { return "kernels"; }`
- append to `kernels/CMakeLists.txt`:
  `add_library(kz SHARED kz.cc)`
  `set_target_properties(kz PROPERTIES OUTPUT_NAME z VERSION 1 SOVERSION 1)`
  (a kernels helper whose soname is `libz.so.1`)
- append to the root `CMakeLists.txt`:
  `target_link_libraries(imce_foundation INTERFACE [=[-Wl,-rpath,\$$ORIGIN/kernels:\$$ORIGIN/../../kernels]=] "-Wl,--no-as-needed" -lz)`
- `foundation/probe/tests/z_test.cc`: `int main(){ return strcmp(zlibVersion(),"kernels")==0 ? 42 : 0; }`

Configure with `-G Ninja -DCMAKE_CXX_COMPILER=g++-15 -DIMCE_CMAKE_DIR=<repo>/cmake`, build, then run ctest. Observed:
- `imce.build.layering ... Passed`
- `readelf -d imce_foundation_link` shows `RUNPATH [$ORIGIN/kernels:$ORIGIN/../../kernels]`
- `ldd imce_foundation_link` shows `libz.so.1 => .../b/kernels/libz.so.1`
- `foundation/probe/imce.foundation.probe.z_test` exits 42, so the foundation consumer ran kernels' code.

An absolute-path variant also passes the check (`<scratch>/reviewer9/x-rpath`):
- `-Wl,-rpath,${CMAKE_BINARY_DIR}/kernels` plus a foundation shared helper `libfoo.so`, and a kernels helper also named `libfoo.so`.
- With `CMAKE_SKIP_BUILD_RPATH ON`, the foundation link probe resolves `libfoo.so => .../b/kernels/libfoo.so`.

Suggested fix: resolve `$ORIGIN` against the directory of each inspected artifact, then apply the same ownership test to every rpath and rpath-link directory as to include directories. Refuse a directory owned by a higher layer, and accept only artifact directories of targets that are in the layer's own closure or in lower layers. Add a failing fixture for this. Alternatively, narrow the claim and build.json to say this route is not checked.

## Non-blocking observations (not defects under the stated scope)

- **No fixture for a missing link library.** The refusal of an absolute link library outside the project that does not exist works: `/nonexistent/libk.a` fails as "raw argument ... not on the allowlist". But no fixture shows it, and the message is the generic allowlist one rather than "does not exist". The compile-side sysroot (`CMAKE_SYSROOT_COMPILE`) is also refused correctly ("compiles with the sysroot ...") but has no fixture; the SYSROOT fixture only exercises the link side.
- **Configure-time copies pass.** A copy made at configure time is a source or include directory in the layer's own tree, so the check passes. Example: `configure_file(kernels/... COPYONLY)` into foundation's build tree, which CMake re-copies whenever kernels' file changes. This is consistent with "checks what the target graph records". The claim could list configure-time copies next to "the inputs of custom commands" for completeness.

## What I verified

- **A1:** Clean `cmake --preset cpu-debug -B <scratch>`, build and ctest: 80/80 pass with g++-15 (GNU 15.2.0) and with clang++-21 (Clang 21.1.8).
- **Review 16's fixes (all hold):**
  - `compileGroups[].sysroot` refused (`CMAKE_SYSROOT_COMPILE` tested).
  - `link.sysroot` refused for linked targets (`CMAKE_SYSROOT_LINK` tested on the probes; a static layer has no link, so it is correctly unaffected).
  - An include directory that is missing and outside the layer's own and lower directories is refused (VANISHED_INCLUDE).
  - A missing absolute library outside the project is refused.
  - The claim now lists filesystem changes made by build steps as not inspected.
- **Evasions that were correctly caught:**
  - `CMAKE_CXX_STANDARD_INCLUDE_DIRECTORIES` and `CMAKE_CXX_STANDARD_LIBRARIES` pointing at kernels.
  - `$<TARGET_OBJECTS>` of a bridge object library, as a source and as an interface link item.
  - Linking or depending on a higher layer's static consumer probe, and on its artifact path. A shared or object consumer probe is refused by CMake itself, as a dependency cycle.
- **Fixtures:** All 51 failing layering fixtures and the passing controls run in the suite. ImceExpect requires both a failure and the check's own diagnostic.
- **A4:** cmake/asc is byte-identical to asc-cmake 8a7dcba's distribution allowlist (compared with `../imce-refs/asc-cmake`), and NOTICE attributes it.
- **A3:** The CI workflow covers both presets with both compilers on ubuntu-26.04.
- **Evidence:** `tools/imce-os validate` reports OK and `claim stale` reports 0 stale. The round-18 logs' sha256 values match the records, and the logs show the stated compilers and 80/80 passes.
- **Repository untouched:** All builds were in scratch, and no file in the repository was changed.

VERDICT: return
