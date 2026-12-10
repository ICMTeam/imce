SUBJECT: 3af1b509e6319091128d1f9b182c30f1ec129806400237791a1e7b1fa6478cf0

Reviewer: claude-reviewer (a fresh agent given only the brief, the diff and AGENTS.md; it wrote none of the node). Local paths are shortened to <repo> and <scratch>.

I reviewed committed HEAD 53b943d. HEAD did not change while I worked. The working tree differs only in `.claude/settings.json`, which is outside this node.

## Findings

### 1. If the build root lies below a symbolic link, a name link to another target's artifact is still accepted (A2; reproduced)

The claim allows the build root to lie below a symbolic link ("above the build root aside"). The code comment at `cmake/ImceCheckLayering.cmake` around line 715 says the same. Two checks are supposed to reject a name link `libx.so -> libx.so.N` when `libx.so.N` is another target's artifact:
- the new test in `_imce_unaliased` (`NOT DEFINED "_owner_of_${_dir}/${_next}"` and `.../${_target_name}`);
- the link search (`DEFINED "_owner_of_${_link_dir}/${_points_to}"`).

Both look up the owner under the build root as written. `_owner_of_` is keyed by the path the codemodel lists. A target that sets its output directory with the real-path spelling (`file(REAL_PATH ...)`) is listed by that absolute real path. Neither lookup finds it, so both checks pass.

Reproduction, in scratch (`S=<scratch>/reviewer26`):
1. `cp -r <repo>/cmake/fixtures/project $S/proj`.
2. Add `proj/kfake/kfake.cc`:
   ```
   // SPDX-License-Identifier: Apache-2.0
   int FixtureFoundationHelper() { return 42; }
   int FixtureKernelsReached() { return 7; }
   ```
3. Append to `proj/CMakeLists.txt`:
   ```cmake
   if(IMCE_EV STREQUAL "REAL_SPELLING")
     set(_out "${CMAKE_BINARY_DIR}/out")
     file(MAKE_DIRECTORY "${_out}")
     file(REAL_PATH "${_out}" _real_out)
     if(NOT IS_SYMLINK "${_out}/libf.so")
       file(CREATE_LINK "libf.so.1" "${_out}/libf.so" SYMBOLIC)
     endif()
     add_library(fixture_fshared SHARED "${CMAKE_CURRENT_SOURCE_DIR}/nested_helper/helper.cc")
     set_target_properties(fixture_fshared PROPERTIES LIBRARY_OUTPUT_DIRECTORY "${_out}" OUTPUT_NAME f)
     target_link_libraries(imce_foundation PUBLIC fixture_fshared)
     add_library(fixture_kshared SHARED "${CMAKE_CURRENT_SOURCE_DIR}/kfake/kfake.cc"
                 "${CMAKE_CURRENT_SOURCE_DIR}/kernels/src/kernels.cc")
     set_target_properties(fixture_kshared PROPERTIES LIBRARY_OUTPUT_DIRECTORY "${_real_out}" OUTPUT_NAME f SUFFIX ".so.1")
     add_dependencies(fixture_kshared fixture_fshared)
   endif()
   ```
4. Run:
   ```
   mkdir -p $S/realp/b && ln -sfn realp $S/linkp
   cmake -S $S/proj -B $S/linkp/b -G Ninja -DCMAKE_CXX_COMPILER=g++-15 -DIMCE_CMAKE_DIR=<repo>/cmake -DIMCE_EV=REAL_SPELLING
   cmake --build $S/linkp/b && ctest --test-dir $S/linkp/b -R imce.build.layering
   ```

What I observed:
- The build succeeds and `imce.build.layering` passes.
- The codemodel lists fixture_kshared's artifact as `/…/realp/b/out/libf.so.1`.
- `imce_foundation_link` links `out/libf.so`, which points to `libf.so.1`.
- `nm -DC out/libf.so` lists `FixtureKernels()`, which comes from `kernels/src/kernels.cc`.
- A program linked with `-lf` that calls `FixtureFoundationHelper()` exits 42. That value comes from the kernels-side library; `helper.cc` returns 1.

Control: the same project with a build directory that has no link above it (`$S/ctl`) fails with "Target fixture_fshared writes its artifact through a symbolic link: out/libf.so". So the spelling mismatch alone causes the pass.

This is the route review 33 reported, which commit 53b943d claims to close. It is still open under a setup the claim explicitly allows, for example a home directory reached through a link, which is common.

Possible fix: compare real paths. Key `_owner_of_` additionally by each artifact's real path, and resolve the name link's directory before the lookup in both checks.

### 2. If the build root is itself a symbolic link, the build-tree link search finds nothing (A2; reproduced)

`find "${_build_root}" -mindepth 1 … -type l -print` runs in `-P` mode. When the starting point is a symbolic link, find examines only the link itself and does not descend. With `-mindepth 1` it then prints nothing and returns 0. So rule 3 ("the build tree holds no symbolic link but the version links") is skipped entirely.

Reproduction:
```
cp -r <repo>/cmake/fixtures/project $S/proj
mkdir $S/realb && ln -sfn realb $S/linkb
cmake -S $S/proj -B $S/linkb -G Ninja -DCMAKE_CXX_COMPILER=g++-15 -DIMCE_CMAKE_DIR=<repo>/cmake -DIMCE_FIXTURE_UPWARD=FAKE_CACHE
cmake --build $S/linkb && ctest --test-dir $S/linkb -R imce.build.layering
```
The test passes, although `linkb/.o/link` is a symbolic link to `linkb/.o/elsewhere`. The same FAKE_CACHE fixture is an expected-fail test in the normal suite.

The claim says that, for every target and for the whole build tree, "any symbolic link in the build tree other than the version links … [is refused]". That is not true when the build directory is given as a symlink, which the claim allows ("above the build root aside"). Combined with finding 1, any route that only the search guards is open.

Possible fix: run find on `${_build_root}/` or on `_real_build_root`, and use a prune pattern built for that same spelling.

## What I verified
- **Review 33's fix in its own spelling.** FIXTURE_ARTIFACT and NAME_LINK_TO_ARTIFACT fail for their stated reasons. Both pass as expected-fail tests. My review-33-style control fails as intended when no symbolic link lies above the build root.
- **A1 with GCC.** `CXX=g++-15 cmake --preset cpu-debug -B <scratch>`, then build and `ctest -j8`: 99/99 pass, GNU 15.2.0. I did not rerun Clang.
- **Evidence.** The round-36 GCC log shows GNU 15.2.0 and 99/99. EVD-BUILD-A1-GCC-36 is bound to a828e5b with its inputs hashed.

I did not take any other claim on trust beyond what is listed above. Nothing was built or modified inside the repository.

VERDICT: return
