SUBJECT: 6506f244a23d5ea048bf8b44e3a31e1ff780b71aadc2f4088d11c567a713197e

Reviewer: claude-reviewer (a fresh agent given only the brief, the diff and AGENTS.md; it wrote none of the node). Local paths are shortened to <repo> and <scratch>.

I reviewed committed HEAD fc6a46d. HEAD did not change while I worked. The working tree differs only in `.claude/settings.json`, which is outside this node, so I ignored it.

## Findings

### 1. When the build root is reached through a symbolic link, a name link can still lead to another target's library if that target is versioned (A2; reproduced)

This is the same route that reviews 33 and 34 reported, reached through `VERSION` instead of `SUFFIX ".so.1"`.

The fix in fc6a46d only looks at whether the file a name link ends at is a **listed** artifact of another target. It checks `_owner_of_${_real_dir}/${_target_name}` and `/${_next}` in `_imce_unaliased`, and `_owner_of_${_real_link_dir}/${_points_to}` in the link search.

For a versioned shared library, however, the codemodel lists only the name link (`libf.so`), not the real file (`libf.so.1.2`). So the real file is never anyone's listed artifact, and both lookups miss it.

A higher-layer helper can therefore set its output directory with the real-path spelling and replace the foundation helper's `out/libf.so` with its own name link. CMake and Ninja treat the two spellings as different outputs, so they do not report the clash. The check also never notices that two targets claim the same real artifact path: `/real/b/out/libf.so` is keyed for both fixture_fshared and fixture_kshared.

Reproduction (in scratch, `S=<scratch>/reviewer27/ev1`):
1. `cp -r <repo>/cmake/fixtures/project $S/proj`
2. Add `$S/proj/kfake/kfake.cc`:
   ```
   // SPDX-License-Identifier: Apache-2.0
   int FixtureFoundationHelper() { return 42; }
   int FixtureKernelsReached() { return 7; }
   ```
3. Append to `$S/proj/CMakeLists.txt`:
   ```cmake
   if(IMCE_EV STREQUAL "VERSIONED")
     set(_out "${CMAKE_BINARY_DIR}/out")
     file(MAKE_DIRECTORY "${_out}")
     file(REAL_PATH "${_out}" _real_out)
     if(NOT IS_SYMLINK "${_out}/libf.so")
       file(CREATE_LINK "libf.so.1.2" "${_out}/libf.so" SYMBOLIC)
     endif()
     add_library(fixture_fshared SHARED "${CMAKE_CURRENT_SOURCE_DIR}/nested_helper/helper.cc")
     set_target_properties(fixture_fshared PROPERTIES LIBRARY_OUTPUT_DIRECTORY "${_out}" OUTPUT_NAME f)
     target_link_libraries(imce_foundation PUBLIC fixture_fshared)
     add_library(fixture_kshared SHARED "${CMAKE_CURRENT_SOURCE_DIR}/kfake/kfake.cc"
                 "${CMAKE_CURRENT_SOURCE_DIR}/kernels/src/kernels.cc")
     set_target_properties(fixture_kshared PROPERTIES LIBRARY_OUTPUT_DIRECTORY "${_real_out}" OUTPUT_NAME f VERSION 1.2)
     add_dependencies(fixture_kshared fixture_fshared)
   endif()
   ```
4. Run:
   ```
   mkdir -p $S/realp/b && ln -sfn realp $S/linkp
   cmake -S $S/proj -B $S/linkp/b -G Ninja -DCMAKE_CXX_COMPILER=g++-15 -DIMCE_CMAKE_DIR=<repo>/cmake -DIMCE_EV=VERSIONED
   cmake --build $S/linkp/b && cmake --build $S/linkp/b
   ctest --test-dir $S/linkp/b -R imce.build.layering
   ```

What I observed:
- The second build prints `ninja: no work to do`.
- `realp/b/out/libf.so -> libf.so.1.2`.
- `nm -DC out/libf.so` lists `FixtureKernels()` (from `kernels/src/kernels.cc`) and `FixtureKernelsReached()`.
- `imce.build.layering ... Passed`, 100% tests passed out of 1.
- The codemodel lists fixture_fshared's artifact as `out/libf.so` and fixture_kshared's as `/…/realp/b/out/libf.so`.
- imce_foundation_link links `out/libf.so`, and its RUNPATH is `…/linkp/b/out`.
- A program linked with `-L realp/b/out -lf` and calling `FixtureFoundationHelper()` exits 42. That value comes from the kernels-side library; `helper.cc` returns 1.

Control: the same project in an ordinary build directory (`$S/ctl`) cannot be built: `ninja: error: build.ninja:304: multiple rules generate out/libf.so`. So the pass depends only on the symlinked build root, which the claim explicitly supports ("These rules hold as well when the build root is reached through a symbolic link … artifacts are matched by their real directories"). As things stand, that sentence and the "when that file is no other target's artifact" clause say more than the check enforces.

Possible fix: key each artifact by its fully resolved real file (follow the name link to its end). Refuse two targets whose artifacts resolve to the same real path. In both name-link checks, compare the link's final real file against that map, not only against the listed artifact names.

## What I verified
- **Review 34's two findings, in their reported forms.**
  - fc6a46d adds the real-directory owner keys and starts `find` at `_real_build_root`, with the prune pattern built for the real spelling.
  - The new tests `linked_root.fake_cache`, `linked_root.real_spelling` and the control `fixture_passes.linked_root` exist and pass in my runs.
  - The fixture-build-directory checks now match both spellings.
- **A1.** I ran `cmake --preset cpu-debug -B <scratch>`, the build, and `ctest -j8`:
  - With CXX=g++-15 (GNU 15.2.0): 102/102 pass.
  - With CXX=clang++-21 (Clang 21.1.8): 102/102 pass.
- **Evidence.** The round-37 logs (GCC/Clang, debug/release) show the right compilers and 102/102. The CMake 3.25.2 log shows 74/74. The records are bound to 53b943d with hashed inputs, which is this repository's normal practice. I did not count the CI record for an earlier commit as a defect, as instructed.
- **A4.** cmake/asc is unchanged since the merge base.
- **A2.** Because of finding 1, A2 is not met on a route the claim says is checked.

Nothing was built or modified inside the repository. All work was done under <scratch>/reviewer27.

VERDICT: return
