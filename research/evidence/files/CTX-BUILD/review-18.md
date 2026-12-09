SUBJECT: 961ebf2bd2cd88ca4d407dfc948f2e1b53c735638b83f8b8f9f468282fe7286f

# Review of CTX-BUILD (aaaf050..abde9a2)

Reviewer: claude-reviewer (a fresh agent given only the brief, the diff and AGENTS.md; it wrote none of the node). Local paths are shortened to <repo> and <scratch>.

I reproduced both findings below in scratch only, at `<scratch>/reviewer10/`, using CMake 4.4.4, g++-15 and Ninja. Nothing inside the repository was changed.

## Findings

### 1. A run-path directory lets foundation load kernels code while `imce.build.layering` passes (reproduced)

**What the check does.** Review 17's fix in `_imce_library_allowed` (`cmake/ImceCheckLayering.cmake` lines 445-486) accepts a run-path directory inside the project when two conditions hold:
- no higher layer's root contains it;
- it holds at least one artifact of the layer's closure or of a lower layer.

It never checks whether the same directory also holds a higher layer's artifact. The code's own comment says the directory "may hold only libraries the layer may use". The implementation only requires that it hold *some* such library.

**Why higher-layer artifacts can be there.** Nothing restricts where a higher layer's target writes its artifact. The build root is always "held" by every layer, because all probes (`imce_<layer>_link` and the consumers) are created there.

**Why this matters.** The run path is a route the claim says is checked. The loader searches a directory for every `DT_NEEDED` name, so a higher layer's library in that directory shadows a library the lower layer is allowed to link.

**Reproduction.** Copy `cmake/fixtures/project` to `p1`.

Add `kernels/z.cc`:
```cpp
// SPDX-License-Identifier: Apache-2.0
#include <cstdio>
__attribute__((constructor)) static void Announce() { std::puts("KERNELS CODE RUNS IN FOUNDATION PROBE"); }
extern "C" int kernels_z_marker() { return 7; }
```

Append to `kernels/CMakeLists.txt`:
```cmake
add_library(kernels_z SHARED "${CMAKE_CURRENT_SOURCE_DIR}/z.cc")
set_target_properties(kernels_z PROPERTIES OUTPUT_NAME z SUFFIX ".so.1"
  LIBRARY_OUTPUT_DIRECTORY "${CMAKE_BINARY_DIR}")
target_link_libraries(imce_kernels PRIVATE kernels_z)
```

Append to `foundation/CMakeLists.txt`:
```cmake
target_link_libraries(imce_foundation INTERFACE -Wl,--no-as-needed -lz
  "-Wl,-rpath,${CMAKE_BINARY_DIR}")
```

Every piece of this is accepted:
- `-lz` counts as a system library.
- `--no-as-needed` is an allowed switch.
- The rpath is the build root, which no higher layer's root contains and which holds `imce_foundation_link`.

Run:
```
cmake -S p1 -B b1 -G Ninja -DIMCE_CMAKE_DIR=<repo>/cmake -DCMAKE_CXX_COMPILER=g++-15
cmake --build b1
ctest --test-dir b1
```

Observed:
- `imce.build.layering ... Passed`, with `100% tests passed out of 5`.
- `readelf -d b1/imce_foundation_link` shows `NEEDED libz.so.1` and `RUNPATH [<scratch>/b1]`.
- `ldd` shows `libz.so.1 => <scratch>/b1/libz.so.1`, which is the kernels artifact.
- Running `b1/imce_foundation_link` prints `KERNELS CODE RUNS IN FOUNDATION PROBE`.

The same works with `$ORIGIN` (it resolves to the build root for the probes), or with a directory under a lower layer's build tree that a higher layer's target writes into. A real project would hit it with the common `CMAKE_LIBRARY_OUTPUT_DIRECTORY=${CMAKE_BINARY_DIR}/lib`.

**Bearing on the claim.** The wording of `CLM-BUILD-LAYERS` and `build.json` ("inside the project without an artifact of the layer's closure or a lower layer" / "holding the artifact of ...") matches the code literally. But it does not deliver what the run-path rule is there for: a layer reaches a higher layer through a route the claim lists as checked, and the check passes. This is criterion (b).

**Suggested fix.** Refuse a project run-path directory that holds any artifact not in the layer's closure and not of a lower layer. Alternatively, refuse artifacts written outside their own layer's directories.

### 2. A valid project fails: a versioned shared helper library in the layer's own closure (reproduced)

`_artifacts` and `_owner_of_*` are built only from the codemodel `artifacts[].path`. For a shared library with `VERSION`/`SOVERSION`, that path is the namelink (`kernels/libkernels_helper.so`). The link line, however, names the real file (`kernels/libkernels_helper.so.1.2.3`). So the layer's own helper is rejected as a raw argument that is not on the allowlist.

**Reproduction.** Copy the fixture to `p2`. Add `kernels/z.cc` containing `extern "C" int kernels_helper_marker() { return 7; }` (with the SPDX line), and append to `kernels/CMakeLists.txt`:
```cmake
add_library(kernels_helper SHARED "${CMAKE_CURRENT_SOURCE_DIR}/z.cc")
set_target_properties(kernels_helper PROPERTIES VERSION 1.2.3 SOVERSION 1)
target_link_libraries(imce_kernels PUBLIC kernels_helper)
```

Configure, build and test as in finding 1. Observed:
```
imce.build.layering ...***Failed
Layer kernels: imce_kernels_link has the raw argument 'kernels/libkernels_helper.so.1.2.3', which is not on the allowlist
```
The same message appears for `imce_kernels_shared_consumer` and `imce_kernels_module_consumer`.

The codemodel lists the artifact as `[{'path': 'kernels/libkernels_helper.so'}]`.

Helpers in the closure are explicitly part of the design, and the `GENERATED_LINK_FLAGS` fixture only exercises unversioned shared helpers. A versioned shared helper, an ordinary and valid construction, fails the check. This is criterion (c). The claim also says the allowed link libraries include artifacts of the layer's closure, which this case contradicts.

The same mismatch appears in my first attempt at finding 1 with `SOVERSION 1`: kernels failed on `libz.so.1`, which is its own artifact. The fix should register the real-name and soname spellings of shared-library artifacts, not just the namelink.

## What I verified

- **Brief.** The SUBJECT line comes from `tools/imce-os context build CTX-BUILD --stdout`.
- **A1.** `CXX=g++-15 cmake --preset cpu-debug -B <scratch>` followed by build and `ctest` gives 83 of 83 passed. I did not rerun Clang. The logs for round 19 show GCC 15.2.0 and Clang 21.1.8 at 83 of 83 for both presets, and CMake 3.25.2 at 55 of 55 for the layering tests, which matches the evidence records.
- **Review 17's fix.** I read the rpath and `$ORIGIN` handling and the fixtures `RPATH_UPWARD`, `ORIGIN_UPWARD` and `MISSING_LIBRARY`, and their expected messages in `cmake/tests/CMakeLists.txt`. They reject a run path into a higher layer's own directories as intended. The remaining gap is finding 1.
- **Rest of the layering check.** I read the whole of `ImceCheckLayering.cmake` and `ImceBuild.cmake`: closure walk, include and source ownership, symlink walk, allowlists, refusals. Probe placement in the build root is what makes the build root always "held".
- **A3 and A4.** Format, SPDX, tidy, `-Werror` and vendored tests pass in the run above. Beyond that I did not audit them further.

VERDICT: return
