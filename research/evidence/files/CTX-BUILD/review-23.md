SUBJECT: abe16d59a17f79d2e267ba411f173db8a88fa969412f144d96e71dd552047352

Reviewer: claude-reviewer (a fresh agent given only the brief, the diff and AGENTS.md; it wrote none of the node). Local paths are shortened to <repo> and <scratch>.

Reviewed the committed HEAD af71f13 (range aaaf050..HEAD). HEAD and the SUBJECT did not change while I worked. The only working-tree change was the out-of-scope `.claude/settings.json`. I modified nothing in the repository. All builds were done in `<scratch>/reviewer15/`.

## Findings

### 1. A linker script listed as a source lets a layer link a higher layer, and the check passes (reproduced)

**What the check does.** The new fallback in `cmake/ImceCheckLayering.cmake` (around lines 805-815) refuses a source that is linked but not compiled and that no target produces. It does so only when the file name ends in `\.(o|obj|a|lib|so|dylib)(\.[0-9]+)*$`.

**Why that is not enough.** CMake puts any source with `EXTERNAL_OBJECT TRUE` on the link line, whatever its name. GNU ld reads any input it does not recognise as a linker script. So a source file with another extension that holds `INPUT(...)` makes a higher layer's archive a link input. This creates no target dependency and no raw link argument, and the check never looks inside the file.

**Reproduction (g++-15, CMake 4.4.4, Ninja).** No custom command, launcher, rule variable or configure-time copy is involved. The script is a checked-in source file, and only a module file is edited.

1. Copy the fixture project:
   ```
   cp -r <repo>/cmake/fixtures/project p3
   ```
2. Create `p3/foundation/probe/deps.x`:
   ```
   EXTERN(_Z14FixtureKernelsv)
   INPUT(kernels/libimce_kernels.a)
   ```
3. Append to `p3/foundation/probe/CMakeLists.txt`:
   ```cmake
   set_source_files_properties("${CMAKE_CURRENT_SOURCE_DIR}/deps.x"
     DIRECTORY "${CMAKE_SOURCE_DIR}" PROPERTIES EXTERNAL_OBJECT TRUE)
   target_sources(imce_foundation INTERFACE "${CMAKE_CURRENT_SOURCE_DIR}/deps.x")
   ```
4. Configure, build and test:
   ```
   cmake -S p3 -B p3b -G Ninja -DIMCE_CMAKE_DIR=<repo>/cmake -DCMAKE_CXX_COMPILER=g++-15
   cmake --build p3b
   ctest --test-dir p3b -R imce.build.layering -V
   ```

**Observed.**
- The clean build succeeded: `[10/15] Linking CXX static library kernels/libimce_kernels.a`, then `[11/15] Linking CXX executable imce_foundation_link`.
- The check printed `-- ImceCheckLayering: foundation;kernels link only downwards` and the result was `Test #3: imce.build.layering ... Passed`.
- `nm -C p3b/imce_foundation_link` shows `T FixtureKernels()`, so kernels code is linked into foundation's link probe. That probe stands for what a consumer of IMCE::foundation gets. The module's tests get the same.
- In `build.ninja`, `foundation/probe/deps.x` is a link input of `imce_foundation_link` and of the static, shared, module and object consumer probes.
- In the codemodel, imce_foundation_link has the source `('foundation/probe/deps.x', compileGroupIndex None)` and depends only on imce_foundation.
- A variant that writes the script with `file(WRITE)` and an absolute `INPUT(<build>/kernels/libimce_kernels.a)` also passes (scratch `p2`).

**Why it counts.**
- The route goes through target sources, which CLM-BUILD-LAYERS says are inspected. Its effect is "a link library that is a higher layer's artifact", which the claim says fails.
- The claim's list of what is not inspected names linker scripts only as "the contents of link libraries outside the project". This file is a source inside the project, and nothing in that list covers it.
- The suite already refuses the same linker-script effect when it comes in through flags (`SCRIPT_TEXT` with `-Wl,-T`, `RAWLINK_RSP` with `@file`). Through a source it passes.
- The run-log scope-note at a29a675 says the class of "a linked-but-not-compiled source no target produces is refused". The suffix rule closes the `.o` and `.a` names, not the class. This is the third return on sources that are linked but not compiled.

**Possible fixes (not tested).**
- Refuse every source with no compile group unless its extension is on a short header allowlist (`.h`, `.hh`, `.hpp`, `.inl`, ...). Any other non-compiled source must then be the output of an allowed target.
- Or state in CLM-BUILD-LAYERS and build.json that a linked source whose name has no object or library suffix (for example a linker script) is not inspected, and judge whether A2 still holds with that limitation.

### No other defects found

- **The review-22 fix works.**
  - Review 22's STATIC-helper reproduction now fails with "… CMakeFiles/fx_k.dir/__/__/kernels/src/kernels.cc.o, the output of fx_k, which is outside the layer's closure and lower layers". kernels code was in `libimce_foundation.a`, so the build did use the route.
  - Under `CMAKE_INTERMEDIATE_DIR_STRATEGY=SHORT` (CMake ≥ 4.2), objects go to `<build>/.o/<hash>/<hash>.o` rather than `CMakeFiles/<t>.dir`. The same route is still refused there, through the suffix rule ("an object file or library no target produces"). The diagnostic misnames the cause, but the check fails closed.
  - Setting a per-directory `CMAKE_CXX_OUTPUT_EXTENSION` did not change the object suffix under SHORT, so I found no way around the suffix rule for real object files.
- **No valid project fails.** The fixture project with `-DCMAKE_INTERMEDIATE_DIR_STRATEGY=SHORT -DCMAKE_UNITY_BUILD=ON` passes 5/5, the layering test included.
- **The new fixtures fail for their stated reasons.** OBJECT_SOURCE, STATIC_OBJECT_SOURCE and LOOSE_OBJECT_SOURCE each pass their regex expect tests. `ImceExpect.cmake` requires both a failure and a matching regex.

## What I verified

- **A1:** `CXX=g++-15 cmake --preset cpu-debug -B <scratch>`, then build and `ctest`, gave 88/88 with GNU 15.2.0. The same with clang++-21 gave 88/88 with Clang 21.1.8. Both runs include the three object-source fixtures.
- **A2:** The four layer targets, module discovery and the probes are as before. The stated limitations leave the check meaningful for target-graph routes, except for finding 1, which is a route the claim says is checked.
- **A3:** The failing fixtures pass their regex tests in both runs.
- **A4:** All 11 files in `cmake/asc` match `cmake/asc.sha256`, and NOTICE attributes asc-cmake. No `cmake/asc` file changed in the last commit.
- **Evidence:**
  - The round-24 logs show GNU 15.2.0 and Clang 21.1.8 at 88/88, and include the new fixtures.
  - The records name commit a29a675, but their tested-input hashes are current: `claim stale` reports 0 of 7 stale, and `validate` reports OK.
  - EVD-BUILD-CI-23 predates the last cmake change. As instructed, I do not count that.
- **Scope:** Apart from research/ records, the only file changed outside the node's outputs is docs/STATUS.md, the shared progress page.

VERDICT: return
