SUBJECT: b2a21a95728b1e67d0786d390962919a6dcbc8ce34defaf4c6bbacf56ced3502

Reviewer: codex (codex exec --sandbox read-only, reasoning effort high; it wrote none of the node). Local paths are shortened to <repo> and <home>.

The neighbour harness fixes all three findings from review 66. It sets CMake 3.25 policies before using `IN_LIST`, checks the exact `not_git` tree passed to the fixture, and compares each neighbour’s raw SHA-256 with the digest of the expected bytes. [ImceListingNeighbours.cmake:13](<repo>/cmake/tests/ImceListingNeighbours.cmake:13)

**BLOCKING — `CLM-BUILD-PRESETS` fails for a Git checkout under `/tmp`.** The ordinary `listing.not_git` test passes a path inside the preset build directory. The new `/tmp/` prefix check treats that path as the harness’s private tree. In a checkout such as `/tmp/imce`, `git rev-parse --show-toplevel` therefore succeeds, and the fixture recursively removes the supplied path and fails before running the SPDX check. Any pre-existing contents at that path are also lost. Both GCC 15 and Clang 21 have recorded preset runs under `/tmp`. [Fixture branch:142](<repo>/cmake/tests/ImceUnsafeNameTree.cmake:142) · [Deletion and failure:157](<repo>/cmake/tests/ImceUnsafeNameTree.cmake:157) · [CTest registration:367](<repo>/cmake/tests/CMakeLists.txt:367) · [GCC run:9](<repo>/research/evidence/files/CTX-BUILD/a1-gcc-15-9.log:9) · [Clang run:9](<repo>/research/evidence/files/CTX-BUILD/a1-clang-21-9.log:9)

Give the neighbour harness an explicit argument for its private tree. Ordinary `not_git` invocations should always allocate their own `mktemp -d` directory. Verify the fix by running both `not_git` tests from a Git checkout under `/tmp`, with a sentinel at the ordinary test’s supplied path that must survive.

**NON-BLOCKING — Claim and evidence status.** I found no regression in `CLM-BUILD-LAYERS`, `CLM-BUILD-CHECKS` or `CLM-BUILD-NOTICE` in `9f24778..b32a5c5`. All four claims still await fresh evidence. Rounds 85/86, NOTICE-31 and CI-44 are pending, so the recorded round-81 failures remain unresolved. I reviewed the committed code and records read-only and did not rerun the write-producing suites.

VERDICT: return
