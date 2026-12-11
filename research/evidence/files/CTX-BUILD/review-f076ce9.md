SUBJECT: 7c37293f5489a6bd01399795cabfd0d49bf520372dc740fd21b6a2bf567400a2

Reviewer: codex (codex exec --sandbox read-only, given AGENTS.md and the brief; it wrote none of the node). Local paths are shortened to <repo>.

**A3 requires return.** In `580d736..f076ce9`, the SPDX check can pass with a tracked, unlicensed script present. A separate Git listing defect can change the check’s outcome while a bound directory’s hash stays current.

1. **The spelling of the Git root changes which files are checked.** I marked an existing unlicensed script under `build/` as tracked in an in-memory index. The physical repository root correctly failed SPDX and named the script. From `docs/`, `/proc/self/cwd/..` names the same root, yet SPDX exited 0 with 47 files checked. CMake resolved `..` lexically during Git detection, selected archive mode, and pruned `build/`. Resolve the physical root before selecting the listing mode, and add this case to the Git fixtures. [Git root detection](<repo>/cmake/ImceSourceFiles.cmake:47)

2. **An indexed file replaced by a directory leaves an input unbound.** `git ls-files --deleted` omits an indexed regular file when a directory occupies its pathname. In a read-only replay, adding an index entry for the existing directory `shim[1]` changed SPDX from exit 0 to exit 1. The OS hash of its containing directory stayed identical. The same case under `docs/notes[1].md` falls inside the declared `docs` binding. Filter directory entries before validating filenames, and retain the rejection for bracketed files on disk. [Git listing filter](<repo>/cmake/ImceSourceFiles.cmake:71) · [OS directory hashing](<repo>/tools/imce_os/model.py:252)

3. **Archive root resolution can fail or select a sibling.** With `-DROOT=unsafe-bookkeeping`, the existing fixture passed on two files with `CDPATH` unset and failed to resolve the same directory with `CDPATH=.` because `cd` printed an extra pathname. `OUTPUT_STRIP_TRAILING_WHITESPACE` also removes a legitimate trailing space from a directory name, which can select its sibling. Clear `CDPATH` and remove only the terminating newline from `pwd` output. [Archive root resolution](<repo>/cmake/ImceSourceFiles.cmake:95)

A1, A2, and A4 have supporting evidence. GCC 15 and Clang 21 each passed all 130 tests in debug and release. Both CMake 3.25 runs passed 78 layering tests. All eight CI jobs succeeded at `16f54f9`, and disabling `-Werror` produced the expected fixture failure. I independently matched all 11 vendored files to upstream `8a7dcba` and verified the attribution in `NOTICE`.

All ten cited non-review records matched their source hashes, 24 declared path bindings, claim specifications, and CTX-OS manifest. The reruns matched the earlier failures’ commands and configurations. The root and `.claude` limits are accurately scope-noted. Finding 2 applies within a bound directory. The committed changes stayed within CTX-BUILD’s outputs and records and preserved the layer and engine invariants. I modified no files.

VERDICT: return