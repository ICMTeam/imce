SUBJECT: caa85764b620cc1598aada504145d5abbddf96b590d74effd0367f46f557db9e

Reviewer: claude-reviewer (a fresh agent given only the brief, the diff and AGENTS.md; it wrote none of the node). Local paths are shortened to <repo> and <scratch>.

I reviewed the committed HEAD 8c5d904 (range aaaf050..HEAD). HEAD and the SUBJECT did not change while I worked. The only working-tree change was the out-of-scope `.claude/settings.json`. I modified nothing in the repository. All builds ran in <scratch>/reviewer16/ (CMake 4.4.4, Ninja).

## Findings

### 1. A file in the source tree with an object-file name, inside a fake `CMakeFiles/<target>.dir/` path, counts as "produced" by that target. A layer can then link a higher layer's archive and the check passes (reproduced)

**What the claim says.** CLM-BUILD-LAYERS and build.json, as narrowed in this commit, say a source that a target links without compiling and whose name is that of an object file or library is refused unless an allowed target produces it ("a source the target links but does not compile (an object file or library by name) that no target produces" fails). Only non-object names are left uninspected.

**What the code does.** In `cmake/ImceCheckLayering.cmake` lines 793-802, a source counts as a target's output if any part of its path matches `/CMakeFiles/([^/]+)\.dir/` and the captured name is any target in the codemodel. The match is not tied to the build tree, nor to that target's real object directory. A checked-in file in the source tree under `foundation/.../CMakeFiles/imce_foundation_link.dir/` is therefore attributed to imce_foundation_link. That target is in foundation's closure, so the suffix rule at lines 810-815 never applies (`_producer` is not empty).

GNU ld reads an input it does not recognise as a linker script, whatever its name. So a `.o`-named file holding `INPUT(...)` pulls in kernels' archive.

**Reproduction.** S=<scratch>/reviewer16. No custom command, launcher, rule variable or configure-time copy is involved: just a checked-in file and one line in a module's CMakeLists.txt.
```
cp -r <repo>/cmake/fixtures/project $S/p1
mkdir -p $S/p1/foundation/probe/CMakeFiles/imce_foundation_link.dir
printf 'EXTERN(_Z14FixtureKernelsv)\nINPUT(kernels/libimce_kernels.a)\n' \
  > $S/p1/foundation/probe/CMakeFiles/imce_foundation_link.dir/deps.o
echo 'target_sources(imce_foundation INTERFACE "${CMAKE_CURRENT_SOURCE_DIR}/CMakeFiles/imce_foundation_link.dir/deps.o")' \
  >> $S/p1/foundation/probe/CMakeLists.txt
cmake -S $S/p1 -B $S/p1b -G Ninja -DIMCE_CMAKE_DIR=<repo>/cmake -DCMAKE_CXX_COMPILER=g++-15
cmake --build $S/p1b
ctest --test-dir $S/p1b -R imce.build.layering -V
nm -C $S/p1b/imce_foundation_link | grep Fixture
```

**Observed.**
- The build succeeded.
- The check printed `-- ImceCheckLayering: foundation;kernels link only downwards` and the result was `imce.build.layering ... Passed`.
- `nm` shows `T FixtureKernels()` linked into foundation's link probe.
- In `build.ninja`, `.../foundation/probe/CMakeFiles/imce_foundation_link.dir/deps.o` is a link input of imce_foundation_link and of the static and shared consumer probes.

**Control.** The same file at `foundation/probe/deps.o` (copy `p2`) is refused as intended: "imce_foundation_link has the source .../foundation/probe/deps.o, an object file or library no target produces".

So a file with an object-file name that no target produces passes the check. The claim says such files are refused, and the route (target sources) is one the claim says is checked. A real ELF object checked in at such a path would pass the same way.

**Possible fix (not tested).** Accept the object-directory attribution only when the source's normalised or real path lies inside the build tree, at that target's actual object directory (`<binary dir of the target>/CMakeFiles/<t>.dir/`). Add a fixture with the spoofed path in the source tree.

### Wording of the latest commit

Apart from finding 1, the new wording matches the code:
- A linked-but-not-compiled source with a non-object name is not inspected. The code applies the suffix rule only to `\.(o|obj|a|lib|so|dylib)(\.[0-9]+)*$`.
- CLM-BUILD-LAYERS and build.json state this identically.
- The scope note at af71f13 explains the narrowing.

I found no other defect.

## What I verified

- **A1.**
  - `CXX=g++-15 cmake --preset cpu-debug -B $S/gcc`, then build and ctest: 100% of 88 passed, compiler /usr/bin/g++-15.
  - `CXX=clang++-21` into `$S/clang`: 100% of 88 passed, compiler /usr/bin/clang++-21.
- **A2.**
  - The four layer targets, the probes and module discovery are unchanged from what earlier reviews checked.
  - The stated limitations (toolchain execution, custom commands, contents of non-object-named linked sources, run-time loader) still leave a meaningful target-graph check, except for finding 1, which bypasses a rule the claim says is enforced.
  - A normal project does not fail: the full suites pass, and so does the unmodified fixture.
- **A3.** The deliberately failing fixtures pass their expect tests in both runs (they are part of the 88).
- **A4.** All 11 files in `cmake/asc` match `cmake/asc.sha256`. NOTICE attributes asc-cmake. The last commit changed no file under `cmake/asc`.
- **Evidence.**
  - The round-25 logs show GNU 15.2.0 and Clang 21.1.8, each at 100% of 88, for both debug and release.
  - The records name af71f13. The last commit changes no code, and `tools/imce-os claim stale` reports 0 of 7 stale.
  - As instructed, I do not count EVD-BUILD-CI-24 covering af71f13.

VERDICT: return
