SUBJECT: 19c60eb666f4719913955459639bdd48bdd2fc9b56bf423ad283e1ae62ccc2bf

Reviewer: codex (codex exec --sandbox read-only, reasoning effort high; it wrote none of the node). Local paths are shortened to <repo> and <home>.

Review 65 is partially fixed at `9f24778`. The harness creates its sentinels in a fresh private directory. On CMake 4.4.4, its independent checks catch a surviving `semicolon` tree, a dangling `bookkeeping_linked` link, and deletion of any listed neighbour, including `tree[`. Three blocking defects remain.

1. **All three neighbour tests fail on the supported CMake 3.25.2.** The harness starts as a separate `cmake -P` process and uses `IN_LIST` without setting policy CMP0057. I ran the committed neighbour-selection loop with CMake 3.25.2. It exited 1 with `Unknown arguments specified` before reaching any assertion. This breaks the full `cpu-debug` CTest run at the documented minimum, with either compiler. Add `cmake_minimum_required(VERSION 3.25)` at the start of the script and include the three neighbour tests in the 3.25.2 run. [ImceListingNeighbours.cmake:22](<repo>/cmake/tests/ImceListingNeighbours.cmake:22) · [ADR 0002:68](<repo>/docs/decisions/0002-toolchain-platforms-conventions.md:68)

2. **`neighbours_kept.not_git` can pass while its own tree survives.** The fixture replaces the supplied `DIR` with `/tmp/imce-not-git.XXXXXX`. The harness checks `${_private}/tree`, which this case never creates. If root registration is omitted for `not_git` alone, the child’s cleanup list is empty, the real tree survives, and all three neighbour tests can pass on CMake 4.4.4. Have the harness allocate the private location under `/tmp` for this case, pass the exact tree path to the child, and check that path after the child exits. Preserve the existing Git diagnostic check. [ImceUnsafeNameTree.cmake:140](<repo>/cmake/tests/ImceUnsafeNameTree.cmake:140) · [ImceListingNeighbours.cmake:48](<repo>/cmake/tests/ImceListingNeighbours.cmake:48)

3. **A rewritten neighbour can pass the content check.** I verified on CMake 4.4.4 that changing the sentinel’s final LF to CRLF still makes `file(READ)` followed by `STREQUAL` report equality. A fixture that makes that change therefore passes the assertion that the neighbour kept its contents. Compare `file(SHA256)` after the case with `string(SHA256)` of the expected sentinel bytes. [ImceListingNeighbours.cmake:42](<repo>/cmake/tests/ImceListingNeighbours.cmake:42)

**NON-BLOCKING — Claim and evidence status.** The first finding affects PRESETS at the supported minimum. I found no separate regression in LAYERS, CHECKS or NOTICE in this diff. Both round-81 debug records correctly report failure during cleanup, before configure, and their source hashes match. At `9f24778`, rounds 83/84, NOTICE-30 and CI-44 had no committed records, so their outcomes and `--tested` coverage remain unverified. I did not rerun the write-producing suites.

VERDICT: return
