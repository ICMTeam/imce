SUBJECT: d9d55420789e4fc89e6e0d8662fa98f149c41b1e5f4dd0d7a39a1be237b4eeea

Reviewer: claude-reviewer (a fresh agent given only the brief, the diff and AGENTS.md; it wrote none of the node). Local paths are shortened to <repo> and <scratch>.

Reviewed committed HEAD 8b6d915 (merge base aaaf050). Neither HEAD nor the working tree changed while I worked; the only uncommitted change is the `.claude/settings.json` change I was told to ignore.

## Findings

### 1. A valid versioned executable fails `imce.build.layering`, which contradicts the claim's own wording (reproduced)

**What the claim and build.json say.** In CLM-BUILD-LAYERS and `research/interfaces/build.json`, the rule that applies to every target refuses "any symbolic link in the build tree other than the version links CMake makes (libx.so -> libx.so.1.2.3, **x -> x-1.2**)". So an executable's version link is described as allowed.

**What the check does.**
- The build-tree link search (`cmake/ImceCheckLayering.cmake` line 857) does accept `x -> x-1.2`.
- But the per-target artifact rule (lines 798-802) refuses it. That rule calls `_imce_unaliased`, which accepts an artifact that is itself a link only when `_name MATCHES "\\.so$"` and the tail is `^(\\.[0-9]+)+$` (lines 458-459).
- The codemodel lists an executable with `VERSION` by its name link (`[{'path': 'fixture_vexe'}]`), and that link is `fixture_vexe -> fixture_vexe-1.2`.
- So any project, or any module added under a layer, that gives an executable a `VERSION` fails the layering test. It does so even when the executable links nothing and touches no layer.

None of the refusals the claim lists covers this, and the claim's parenthetical says it is allowed. It is a valid project that fails, and a claim that does not match the check. It is fail-closed, so it opens no route upward.

**Reproduction:**
```
S=<scratch>/ev; cp -r <repo>/cmake/fixtures/project $S/proj
mkdir -p $S/proj/kfake
printf '// SPDX-License-Identifier: Apache-2.0\nint main() { return 0; }\n' > $S/proj/kfake/main.cc
cat >> $S/proj/CMakeLists.txt <<'EOF2'
if(IMCE_EV STREQUAL "VEXE")
  add_executable(fixture_vexe "${CMAKE_CURRENT_SOURCE_DIR}/kfake/main.cc")
  set_target_properties(fixture_vexe PROPERTIES VERSION 1.2)
endif()
EOF2
cmake -S $S/proj -B $S/vexe -G Ninja -DCMAKE_CXX_COMPILER=g++-15 -DIMCE_CMAKE_DIR=<repo>/cmake -DIMCE_EV=VEXE
cmake --build $S/vexe
ctest --test-dir $S/vexe -R 'imce.build.layering$' --output-on-failure
```

**Observed:**
- The build succeeds and creates `vexe/fixture_vexe -> fixture_vexe-1.2`.
- ctest shows `imce.build.layering ...***Failed` with:
  `ImceCheckLayering: a layer links only the layers below it / Target fixture_vexe writes its artifact through a symbolic link: fixture_vexe`.
- Control: the same copy configured without `-DIMCE_EV` gives `imce.build.layering ... Passed`.
- The same failure appears with the build root reached through a symbolic link.

**Possible fixes:** accept in `_imce_unaliased` the executable form `x -> x-<digits>` beside it, when that file is no target's artifact (the rule the link search already applies). Or list versioned executables explicitly among the refusals and remove `x -> x-1.2` from the claim and build.json.

## What I verified

**Review 35's finding is closed.**
- The new key on real directory plus name, and the new fully-resolved-file key, both refuse review 35's exact reproduction: kernels sources in `fixture_kshared` (`VERSION 1.2`, real spelling) under a build root behind a symbolic link. Output: "Targets fixture_fshared and fixture_kshared write the same artifact" and "... have artifacts that are one file".
- Two further variants are also refused, in both build orders:
  - `fixture_fshared` as plain `libf.so.1` (by `SUFFIX`).
  - `fixture_kshared` with `VERSION 1.2 SOVERSION 1` in the real spelling.
- `linked_root.versioned_spelling` fails for its stated reason.

**No new false positive from that change.** Versioned shared helpers (`VERSION`/`SOVERSION`, chains `libx.so -> libx.so.1 -> libx.so.1.2.3`) in a shared `lib/` directory pass the new check, with a plain and with a symbolically linked build root. They fail only because of the versioned-executable issue in finding 1.

**One other route considered, not a defect.** `_imce_library_allowed` remaps `X.so.N` to `X.so` without checking that `X.so` is a name link to that file. The only files it can admit that way are files no target writes: a target's real versioned file would collide with `X.so`, which is now refused. Any other file comes from a custom command or configure step, which are listed limitations, or is a prebuilt file, which gives nothing that an absolute library path outside the project, already allowed, does not.

**A1.**
- `cmake --preset cpu-debug -B <scratch>`, build, then `ctest -j8`: 103/103 pass with CXX=g++-15 (GNU 15.2.0) and with CXX=clang++-21 (Clang 21.1.8).

**Evidence.**
- The round-38 logs (GCC/Clang, debug/release) show the right compilers, 103/103, and include `linked_root.versioned_spelling`.
- The CMake 3.25.2 log shows 75/75.
- `tools/imce-os validate` returns OK, and `claim stale` reports 0 of 7 stale.
- The records are bound to fc6a46d with hashed inputs that match the current tree, which is this repository's normal practice.
- I did not count the CI record for an earlier commit as a defect.

**A3.** CI runs both CPU presets with both compilers. Every format, tidy, SPDX and -Werror fixture passes its expect test.

**A4.** cmake/asc has not changed since it was added on this branch, the vendored test passes, and NOTICE attributes asc-cmake.

**A2.** Apart from finding 1, I found no upward route through a checked path.

Nothing was built or modified inside the repository. All work was done under <scratch>/reviewer28.

VERDICT: return
