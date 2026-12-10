SUBJECT: a313f9e97bebcd2b4194e8147162492169798c0f6ea0f04e0cd6c6773bc08c1a

Reviewer: codex (codex exec --sandbox read-only, reasoning effort high, given AGENTS.md and the brief; it wrote none of the node). Local paths are shortened to <repo>.

At `33a76b4`, item 3 is fixed. Fixture setup clears the inherited index override and verifies the index-only entries before removing their working files. Item 2’s `git add` false pass is also fixed. Items 1, 2, 4 and 5 have the remaining defects below.

**BLOCKING**

1. **Item 1 — a tracked file can still disappear on a permission error.** Force-add `build/alias/tool.sh` under ignored `build/`. Move `alias` to `build/private/real`, replace `alias` with a symlink to `private/real`, and remove search permission from `private`. Git can still emit the cached name. The filter’s `-d` test on `build/alias` then fails because resolving the link requires searching `private`. Line 146 breaks out of the loop, drops `tool.sh`, and returns success. Use a lookup that distinguishes `ENOENT` and `ENOTDIR` from `EACCES` and other errors. Add the linked-parent case alongside the direct-parent fixture. [cmake/ImceSourceFiles.cmake:146](<repo>/cmake/ImceSourceFiles.cmake:146)

2. **Item 2 — archive cleanup can fail and the fixture can still pass.** If the temporary parent loses write permission before cleanup, `file(REMOVE_RECURSE)` can leave the directory behind and execution can reach the success marker. I confirmed in CMake script mode that removal of an unremovable entry returned normally with the entry still present. Use a removal command whose exit status `_run` checks, or verify that the directory is absent before reporting success. [cmake/tests/ImceUnsafeNameTree.cmake:287](<repo>/cmake/tests/ImceUnsafeNameTree.cmake:287)

3. **Item 4 — the archive fixture can pass for an unrelated Git failure.** With `TMPDIR` inside the checkout, `mktemp -d` places the fixture inside that work tree. Normally setup then aborts before SPDX runs. With `GIT_CONFIG_GLOBAL` pointing to malformed configuration, setup instead accepts the failed `rev-parse`, and SPDX emits the expected `no Git work tree at` for the same configuration error. I verified that `find_package(Git REQUIRED)` succeeds in this case and that SPDX emits the matching diagnostic inside this checkout. Select a temporary parent outside the checkout, falling back when needed, and require Git’s specific no-repository diagnostic under `LC_ALL=C` during setup. [cmake/tests/ImceUnsafeNameTree.cmake:128](<repo>/cmake/tests/ImceUnsafeNameTree.cmake:128)

4. **Item 5 — the assertion rejects correct output when the checkout path contains a space.** The `[^ ]*` before `listing-build_file/out` cannot consume the second absolute path. I tested the committed regex with both required diagnostics. It matched under `/src/repo` and failed under `/src/my repo`. Check the SPDX diagnostic and each complete filename independently, using literal matching for the paths. [cmake/tests/CMakeLists.txt:395](<repo>/cmake/tests/CMakeLists.txt:395)

**NON-BLOCKING**

The fixture source still names the retired `imce.build.spdx.outside_git_refused` test. Update the comment to name `imce.build.spdx.subdirectory_refused`. [cmake/fixtures/tree/src/a.cc:3](<repo>/cmake/fixtures/tree/src/a.cc:3)

Item 6 remains for the next CI record. This was a code pre-review with read-only script probes. I changed no files and ran no configure, build, or CTest command.

VERDICT: return