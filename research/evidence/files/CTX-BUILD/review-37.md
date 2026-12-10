SUBJECT: bfbc1fbd97edf79539495d424fd198ce4a22d92afb7f8811a6c9e33960327b95

Reviewer: claude-reviewer (a fresh agent given only the brief, the diff and AGENTS.md; it wrote none of the node). Local paths are shortened to <repo> and <scratch>.

The review covers committed HEAD 3e28059. HEAD and the working tree did not change while I worked. The only modified file was `.claude/settings.json`, which I ignored as instructed.

## Findings

### 1. The fix for review 36 accepts symbolic links that CMake never makes, on any artifact. The claim says these are refused. Reproduced.

In `cmake/ImceCheckLayering.cmake`, `_imce_unaliased` (lines 460-462) now accepts this:

```cmake
AND ((_name MATCHES "\\.so$" AND _tail MATCHES "^(\\.[0-9]+)+$")
     OR _tail MATCHES "^-[0-9][0-9.]*$")
```

The new `-N` branch does not check that the artifact belongs to an executable. Any artifact name passes: a static archive, an object library's output, anything. The build-tree link search (line 860) already accepted `^(\.[0-9]+)+$|^-[0-9][0-9.]*$` for any name. Until now, `_imce_unaliased` kept the per-artifact rule to shared libraries. This commit removed that limit for the `-N` form.

CLM-BUILD-LAYERS and `research/interfaces/build.json` state three things that are now false:
- "For every target of the project ... an artifact written through a symbolic link [is] refused".
- "a link library that is ... an artifact reached through a symbolic link (a shared library's name link to its versioned file beside it aside ...)" fails the check.
- "any symbolic link in the build tree other than the version links CMake makes (libx.so -> libx.so.1.2.3, x -> x-1.2)" is refused.

A static library written through `libfx_h.a -> libfx_h.a-1` is none of these exceptions. The check passes it.

**Reproduction.** Copy `cmake/fixtures/project` to scratch, add `h.cc` (`// SPDX-License-Identifier: Apache-2.0` / `int fixture_h() { return 1; }`), and append to the copy's `CMakeLists.txt`:

```cmake
add_library(fx_h STATIC "${CMAKE_CURRENT_SOURCE_DIR}/h.cc")
add_custom_command(TARGET fx_h POST_BUILD
  COMMAND sh -c "cp -f $<TARGET_FILE:fx_h> $<TARGET_FILE:fx_h>${EV_TAIL} && ln -sf $<TARGET_FILE_NAME:fx_h>${EV_TAIL} $<TARGET_FILE:fx_h>"
  VERBATIM)
target_link_libraries(imce_foundation PRIVATE fx_h)
```

Then run `cmake -S project -B b -DIMCE_CMAKE_DIR=<repo>/cmake -DCMAKE_CXX_COMPILER=g++-15 -G Ninja -DEV_TAIL=-1 && cmake --build b && ctest --test-dir b -R imce.build.layering`.

- **`EV_TAIL=-1` at HEAD:** `b/libfx_h.a -> libfx_h.a-1`, and the output is `imce.build.layering ... Passed`.
- **Control, `EV_TAIL=.1` at HEAD:** Failed with "Target fx_h writes its artifact through a symbolic link: libfx_h.a" and "imce_foundation_link links the library 'libfx_h.a', an artifact reached through a symbolic link". This is the rule the claim states.
- **Regression, `EV_TAIL=-1` with HEAD~1's `cmake/` as `IMCE_CMAKE_DIR`:** Failed with the same two diagnostics. This commit introduced the change.

**Impact.** The link target must be a file that is no target's artifact. This alone therefore does not create a layer route: putting higher-layer code into `libfx_h.a-1` would take a custom-command content change, which the claim lists as not inspected. The defect is that the claim and `build.json` say more than the check enforces, on a rule they list as checked.

**Fix.** Accept the `-N` tail only when the artifact's owner is an EXECUTABLE, and the `.N` tail only for `.so` names. Apply the same limit in the build-tree link search, or narrow the claim's wording to the shape-based rule the check really applies.

## What I verified
- **A1:** I built HEAD from `git archive` in scratch with `cmake --preset cpu-debug -B <scratch>`. With GNU 15.2.0 and with Clang 21.1.8, configure, build and ctest each passed, 100% of 103 tests.
- **Review 36's finding is fixed:** the GENERATED_LINK_FLAGS control now includes `fixture_vexe` (VERSION 1.2), and it passes in both runs.
- **Versioned executable with `ENABLE_EXPORTS` in a layer closure:** it fails on `-Wl,--export-dynamic` being outside the allowlist. The allowlist is documented, so this fail-closed result is not a defect.
- **Evidence integrity:** `tools/imce-os validate` returns OK and `claim stale` reports 0 stale. The round-39 logs show the compilers and commands the records claim, with 103/103 for both compilers in each preset and 75/75 for CMake 3.25. The -Werror control (`werror-control-39.txt`) shows the fixture detecting `IMCE_WARNINGS_AS_ERRORS=OFF`. The vendored, format, SPDX and tidy tests and their failing fixtures all passed within the ctest runs above.
- **Not re-audited in full:** the 67 existing UPWARD fixture modes, covered by reviews 9-36. My scope was the change in this commit and new routes from it.

VERDICT: return
