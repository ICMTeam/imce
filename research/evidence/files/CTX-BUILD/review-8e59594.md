SUBJECT: 18822c50c620d80dcaa4add16d0e447553eea3a7f981b798c6c24cff69b925a5

Reviewer: codex (codex exec --sandbox read-only, reasoning effort high; it wrote none of the node). Local paths are shortened to <repo> and <home>.

At `8e59594`, the cleanup in `ImceUnsafeNameTree.cmake` fixes review 64 for the registered cases. `not_git` removes only its `mktemp` directory. Only `bracket_root` removes the `[`-ending path. The other cases track their roots, wrapper scripts and links where they create them. The new regression harness has two blocking defects.

1. **The harness can delete a pre-existing neighbour and report success.** If `build/cpu-debug/cmake/tests/neighbours-not_git-git.sh` already contains a developer’s file, `file(WRITE)` truncates it. The existence check then passes, and `file(REMOVE)` deletes it. Create a fresh private parent for each invocation and put both the fixture root and its sentinels inside it. [Sentinel creation, line 8](<repo>/cmake/tests/ImceListingNeighbours.cmake:8) · [Deletion, line 19](<repo>/cmake/tests/ImceListingNeighbours.cmake:19)

2. **The regression misses a fixture that leaves its own tree behind.** If the append of `${DIR}` to `_made` is omitted, the `semicolon` case leaves its entire Git tree behind. Its internal absence check iterates the same empty list, and `neighbours_kept.semicolon` still passes because all four sentinels exist. Both new tests would also pass if the old unconditional deletion of `${DIR}[` returned. Check the expected directory contents independently after the child exits. For `semicolon`, require the root to be absent and the sentinels, including a `[`-ending neighbour, to retain their contents. Exercise a link-producing case and check the link path with `IS_SYMLINK` so a dangling link also fails. [Root registration, line 158](<repo>/cmake/tests/ImceUnsafeNameTree.cmake:158) · [Internal absence check, line 325](<repo>/cmake/tests/ImceUnsafeNameTree.cmake:325) · [Harness assertion, line 16](<repo>/cmake/tests/ImceListingNeighbours.cmake:16)

**NON-BLOCKING — Claim status.** I found no separate regression in PRESETS, LAYERS, CHECKS or NOTICE in the committed diff. Fresh verification remains open for all four. Both round-81 debug records correctly say `fail`: cleanup hit `Permission denied` at `upward-unreadable-directory/shim/h` before either compiler’s preset ran. Those records establish no preset outcome. [GCC log, line 1](<repo>/research/evidence/files/CTX-BUILD/a1-gcc-15-81.log:1) · [Clang log, line 1](<repo>/research/evidence/files/CTX-BUILD/a1-clang-21-81.log:1)

VERDICT: return
