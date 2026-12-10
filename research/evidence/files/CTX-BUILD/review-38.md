SUBJECT: 5ed8e2e9428e7e04f024b9bff2ead8d579d00058d52be8da9e6d9edd584fcb3f

Reviewer: claude-reviewer (a fresh agent given only the brief, the diff and AGENTS.md; it wrote none of the node). Local paths are shortened to <repo> and <scratch>.

I reviewed committed HEAD 997ca23 (`git log aaaf050..HEAD`). HEAD and the working tree did not change while I worked. The only uncommitted change is `.claude/settings.json`, which I ignored as instructed.

## Findings

### 1. Unversioned shared libraries and executables written through version-shaped links still pass. The claim says these are refused. Reproduced.

The fix for review 37 asks `_imce_on_version_chain` only whether the link's name belongs to an artifact the codemodel lists as SHARED_LIBRARY or EXECUTABLE, and whether the target has the right shape (`.N…` or `-N…`). It does not ask whether CMake makes any version link for that target. The codemodel does not record VERSION or SOVERSION. So a shared library or executable with no VERSION, whose artifact a build step replaces with a link of that shape, passes both checks:
- the per-target artifact rule (`_imce_unaliased`);
- the build-tree link search.

CLM-BUILD-LAYERS and `research/interfaces/build.json` both say the following, and it is not true for these targets:
- "an artifact written through a symbolic link (its own version link aside) [is] refused";
- "any symbolic link in the build tree other than the version links CMake makes for a shared library or an executable the codemodel lists (...)" is refused.

**Reproduction.** Copy `cmake/fixtures/project` to scratch (`<s>/unv/project`). Add `h.cc` (`// SPDX-License-Identifier: Apache-2.0` / `int fixture_h() { return 1; }`) and `m.cc` (same header / `int main() { return 0; }`). Append to the copy's `CMakeLists.txt`:

```cmake
# No VERSION, no SOVERSION: CMake makes no version link for either target.
add_library(fu_s SHARED "${CMAKE_CURRENT_SOURCE_DIR}/h.cc")
add_custom_command(TARGET fu_s POST_BUILD
  COMMAND sh -c "mv -f $<TARGET_FILE:fu_s> $<TARGET_FILE:fu_s>.9 && ln -s $<TARGET_FILE_NAME:fu_s>.9 $<TARGET_FILE:fu_s>"
  VERBATIM)
add_executable(fu_x "${CMAKE_CURRENT_SOURCE_DIR}/m.cc")
add_custom_command(TARGET fu_x POST_BUILD
  COMMAND sh -c "mv -f $<TARGET_FILE:fu_x> $<TARGET_FILE:fu_x>-9 && ln -s $<TARGET_FILE_NAME:fu_x>-9 $<TARGET_FILE:fu_x>"
  VERBATIM)
target_link_libraries(imce_foundation PRIVATE fu_s)
```

Then run `cmake -S project -B b -DIMCE_CMAKE_DIR=<repo>/cmake -DCMAKE_CXX_COMPILER=g++-15 -G Ninja && cmake --build b && ctest --test-dir b -R imce.build.layering`.

Observed:
- The build tree holds `b/libfu_s.so -> libfu_s.so.9` and `b/fu_x -> fu_x-9`. Neither link is one CMake makes; both targets are unversioned.
- The output is `imce.build.layering ... Passed`.

A second case passes the build-tree search for the same reason. A listed versioned library `libfv.core.so` (VERSION 1.2.3) gets an extra link `libfv.core.so.7 -> libfv.core.so.7.0` beside it, which CMake never makes for that library, and it is accepted.

**Impact.** The file the link reaches is no target's artifact. Getting a higher layer's code into it would take a custom-command content change, which the claim lists as not inspected. So I found no layer route here; the defect is that the claim says more than the check enforces.

This is the same class as review 37's finding, which returned the node. The commit message says the class is now closed ("accepted only on the chain CMake makes for an artifact the codemodel lists"), but it is only narrowed from "any artifact" to "any shared library or executable artifact, by shape".

**Fix, either of:**
- Reword the claim and `build.json` to what the check does: "links of the shape CMake gives version links (libx.so[.N…] -> libx.so.N…, x -> x-N…) on a shared library or executable the codemodel lists, to a file beside them that is no target's artifact".
- Or make the check match the actual VERSION and SOVERSION, from a source other than the codemodel.

## What I verified
- **A1:** I built HEAD from `git archive` in scratch with `cmake --preset cpu-debug -B <scratch>`.
  - GNU 15.2.0: configure, build and ctest all passed (exit 0), 104/104.
  - Clang 21.1.8: configure, build and ctest all passed (exit 0), 104/104.
  - `imce.build.layering.fixture_fails.archive_version_link` passed in both.
- **Review 37's finding is fixed:** I reran its exact reproduction (static archive `fx_h` with a POST_BUILD link).
  - `EV_TAIL=-1`: now fails with "Target fx_h writes its artifact through a symbolic link", "The build tree has a symbolic link…" and "an artifact reached through a symbolic link".
  - `EV_TAIL=.1`: same diagnostics.
- **ARCHIVE_VERSION_LINK fixture:** it is configure-only (NO_BUILD), so its link survives to the check. It fails for its stated reason: the per-target message names `libfixture_fx.a`. If the per-target change were reverted, the test would fail on its regex. The build-tree search change has no fixture of its own, but I checked it by hand: a stray `bogus -> bogus-1` and `libnot.so -> libnot.so.1` in the build root are refused.
- **Valid projects still pass:**
  - shared library with VERSION 1.2.3 and SOVERSION 1 and a dotted OUTPUT_NAME (two-link chain);
  - shared library with SOVERSION only and a dashed name;
  - MODULE library;
  - executables with VERSION 2.0 and with VERSION 3 under OUTPUT_NAME `tool-7`.

  With all of these in one copy of the fixture, `imce.build.layering` passed.
- **Other routes through the new code, none found:**
  - the `.so` strip in `_imce_library_allowed`;
  - `SUFFIX ".so.N"` tricks by a higher-layer library (still refused by the per-target `.so$` rule or the owner checks);
  - exe-form links on shared-library names.
- **Evidence integrity:**
  - `tools/imce-os validate` returns OK; `claim stale` reports 0 stale.
  - The round-40 logs show the stated compilers (GNU 15.2.0, Clang 21.1.8, CMake 3.25.2) and the stated commands.
  - Pass counts are 104/104 for both presets with both compilers, and 76 for CMake 3.25. These are consistent with the added fixture.
  - The records are bound to the parent commit 3e28059, but their tested-input hashes are current.
- **Not re-audited in full:** the earlier UPWARD fixture modes, which reviews 9-37 covered.

VERDICT: return
