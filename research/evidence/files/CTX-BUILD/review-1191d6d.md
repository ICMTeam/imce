SUBJECT: 2b984921ef899892c7dc6500e16e8d17a3c5317a49b7ed9e59bcf048ba92bc3a

Reviewer: codex (codex exec --sandbox read-only, reasoning effort medium; it wrote none of the node). Local paths are shortened to <repo> and <home>.

All ten cited records have passing verdicts, match their result-file SHA-256 hashes, and support the claims that cite them. The four claim statements are unchanged since `9595f41`.

- Each GCC 15 and Clang 21 run passed 181/181 tests under both CPU presets. Both CMake 3.25.2 layering runs passed 78/78.
- Both `-Werror` controls detected the disabled policy. The fixture compiled with the expected unused-variable warning, and the test reported that compilation had unexpectedly succeeded.
- All 11 vendored files matched their recorded upstream hashes. `NOTICE` identifies the asc-cmake source, pinned commit, and Apache-2.0 license.
- All four CI jobs passed in both the pull-request and push runs. The PR head and squash merge have the same Git tree, `e85450f`.

The permission-list and generated status changes are non-blocking. No CTX-BUILD output or test changed. This review used recorded results only.

VERDICT: accept
