SUBJECT: a213cddb1bd12b29ba75cc8a5908c2ca252c8df4da68ace8000702729917e24a

Reviewer: claude-reviewer (a fresh agent given only the brief, the diff and AGENTS.md; it wrote none of the node). Local paths are shortened to <repo> and <scratch>.

**Note on the subject.** HEAD stayed at a29a675 for the whole review, and the SUBJECT above is what the brief gave at that commit. While I was working, someone else left uncommitted changes in the working tree: `research/claims/CLM-BUILD-CHECKS.yaml` and `research/runs/2026-12.jsonl` were modified, and `EVD-BUILD-CI-23.yaml` and `actions-23.json` appeared as untracked files. The brief now gives `SUBJECT: 84eff443…`. I reviewed the committed tree (a29a675) and did not review those uncommitted records.

## Findings

### 1. The review-21 route still passes when the helper is a STATIC library instead of an OBJECT library (reproduced)

**What the fix does.** The new source check in `cmake/ImceCheckLayering.cmake` (lines ~782-800) works out which target produced a source by looking it up in `_owner_of_*` and `_real_owner_of_*`. Both maps are built only from the codemodel's `artifacts` lists.

**Why it misses this case.** The codemodel lists object files as artifacts only for OBJECT libraries. For a STATIC (or SHARED, or executable) helper, the artifact is just `libfx_k.a`, and its object files are listed nowhere. A layer can name such a helper's object file as a plain source. Nothing records a target dependency, so the helper never enters the layer's closure and is never inspected. The object file sits in foundation's own build directory, so the location check passes too. Ninja still builds the object through the file edge, even with EXCLUDE_FROM_ALL.

**Reproduction (g++-15, CMake 4.4.4, Ninja).** I copied `cmake/fixtures/project` to `<scratch>/p1` and appended this to `p1/foundation/probe/CMakeLists.txt`, a module file that a module node may write:

```cmake
add_library(fx_k STATIC EXCLUDE_FROM_ALL "${CMAKE_SOURCE_DIR}/kernels/src/kernels.cc")
target_include_directories(fx_k PRIVATE "${CMAKE_SOURCE_DIR}/kernels/include")
set(_o "${CMAKE_CURRENT_BINARY_DIR}/CMakeFiles/fx_k.dir/__/__/kernels/src/kernels.cc.o")
set_source_files_properties("${_o}" PROPERTIES GENERATED TRUE EXTERNAL_OBJECT TRUE)
target_sources(imce_foundation PRIVATE "${_o}")
```

Then:

```
cmake -S p1 -B p1b -G Ninja -DIMCE_CMAKE_DIR=<repo>/cmake -DCMAKE_CXX_COMPILER=g++-15
cmake --build p1b
ctest --test-dir p1b -R imce.build.layering -V
```

**Observed.**
- The check prints `-- ImceCheckLayering: foundation;kernels link only downwards`, and the result is `1/1 Test #3: imce.build.layering ... Passed`.
- `nm -C p1b/foundation/libimce_foundation.a` shows `kernels.cc.o: T FixtureKernels()`, so kernels code is inside foundation's archive.
- In the codemodel, `fx_k` has artifacts `[foundation/probe/libfx_k.a]` and source `kernels/src/kernels.cc`.
- In the codemodel, `imce_foundation` has no dependencies, and its sources include `<p1b>/foundation/probe/CMakeFiles/fx_k.dir/__/__/kernels/src/kernels.cc.o`.

**Control.** The review-21 OBJECT-library version of the same snippet (`<scratch>/p2`) now fails as intended: "Layer foundation: imce_foundation has the source …/fx_kobj.dir/__/__/kernels/src/kernels.cc.o, the artifact of fx_kobj, which is outside the layer's closure and lower layers".

**Why it counts.** The route uses only `add_library`, `target_sources` and source properties: no custom command, launcher, rule variable, configure-time copy or run-time lookup. CLM-BUILD-LAYERS and build.json now say the check fails on "a source file that is the artifact (such as an object file) of a target outside the layer's closure and lower layers". A reader takes that to cover any target's object file. The code enforces it only for OBJECT libraries. So the claim says more than the check enforces, and A2 ("link only downwards") can be broken through the route the claim says is checked. Only the helper's kind changed from review 21.

**Possible fixes (not tested).**
- Refuse any source inside another target's object directory (`<target dir>/CMakeFiles/<t>.dir/`) unless that target is in the layer's closure or a lower layer. Add a fixture for the STATIC case.
- Or refuse object-file sources (EXTERNAL_OBJECT, `.o`) in the build tree that are not artifacts of the closure or a lower layer.
- Or narrow the claim and build.json to "an artifact the codemodel lists (the objects of an OBJECT library)", and list other targets' object files among what is not inspected.

## What I verified

- **The review-21 fix.**
  - The OBJECT-library route now fails with the new diagnostic.
  - Fixture OBJECT_SOURCE builds an EXCLUDE_FROM_ALL OBJECT helper on kernels code and names its object as a source of imce_foundation.
  - Its expect test `imce.build.layering.fixture_fails.object_source` passed with its own regex in my GCC and Clang runs.
  - The source path is normalized and its real path resolved, so a symbolic link to the artifact is matched.
  - The new check flags a helper with no layer rank unless it is in the closure. I found no valid construct this makes fail: `$<TARGET_OBJECTS>` of a closure target is still accepted, and all 86 tests pass.
- **A1.** I ran `cmake --preset cpu-debug -B <scratch>`, the build, and `ctest` in scratch: 86/86 with GNU 15.2.0 and 86/86 with Clang 21.1.8.
- **A2.** The four layer targets and module discovery are as in earlier reviews, and the existing fixtures pass. The stated limitations leave the check meaningful for target-graph routes, except for finding 1, where the claim overstates what is enforced.
- **A3, A4.** The failing fixtures pass their regex tests in both runs. Vendoring and NOTICE are unchanged since review 21.
- **Evidence integrity.**
  - The round-23 logs show GNU 15.2.0 and Clang 21.1.8 at 86/86, CMake 3.25.2 at 58/58, and a -Werror control with ctest_exit 8 and the fixture detected. Each includes object_source.
  - The records are bound to a4dfff8, the parent of HEAD. Their tested-input hashes are current: `claim stale` reports "0 stale of 7 claims", and `validate` reports OK.
  - The committed CI evidence (EVD-BUILD-CI-22) ran at b70aa61, against an older `cmake/` hash. The workflow is unchanged, so I do not count this as material.
- Nothing in the repository was modified by me. The new working-tree changes listed above came from another party during the review.

VERDICT: return
