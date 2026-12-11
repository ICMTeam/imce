SUBJECT: 3ef7405e7b7fe0fac375f5723413ff97ba4b08142b00b81c6cd30299fa2a7240

Reviewer: codex (codex exec --sandbox read-only, reasoning effort high; it wrote none of the node). Local paths are shortened to <repo> and <home>.

**Review 67 is fixed at `252466a`.** The ordinary `listing.not_git` test passes only `DIR`. The fixture allocates a fresh directory with `mktemp -d` before setup or cleanup, so a checkout under `/tmp` and a pre-existing file at `DIR` are safe. The neighbour test passes the fixture tree explicitly through `NOT_GIT_DIR` and places a sentinel at the separate `DIR`. After the child exits, it checks the sentinel’s SHA-256 against the expected bytes and verifies that the fixture tree is gone, including any dangling link. The required Git diagnostic still applies. [CTest registration](<repo>/cmake/tests/CMakeLists.txt:367) · [Fixture directory selection](<repo>/cmake/tests/ImceUnsafeNameTree.cmake:142) · [Harness setup](<repo>/cmake/tests/ImceListingNeighbours.cmake:29) · [Independent assertions](<repo>/cmake/tests/ImceListingNeighbours.cmake:61)

**All four claims stand on incremental review.** The fix removes the known `CLM-BUILD-PRESETS` failure. I found no regression in `CLM-BUILD-LAYERS`, `CLM-BUILD-CHECKS` or `CLM-BUILD-NOTICE`, and no weakened acceptance test or unsound new record.

**NON-BLOCKING — Evidence freshness.** The brief still marks all four claims stale. The 46 SPDX passes on each CMake version and the regression checks were reported by the requester. I reviewed the committed diff read-only without rerunning the suites. Rounds 85/86, NOTICE-31 and CI-44 are pending. The recorded round-81 GCC and Clang debug failures remain unresolved until matching passes cover every previously tested path by name.

VERDICT: accept
