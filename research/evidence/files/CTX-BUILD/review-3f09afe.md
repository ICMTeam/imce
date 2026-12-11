SUBJECT: c465510634e64e0591f3608488bd66e4522b39a452cef9bca1b96fab9f4a594d

Reviewer: codex (codex exec --sandbox read-only, given AGENTS.md and the brief; it wrote none of the node). Local paths are shortened to <repo>.

**CTX-BUILD requires return.** The archive listing can pass A3 with unlicensed files present, and the full-suite records still omit one input that can change the SPDX result.

1. **A linked archive root silently skips every file.** The SPDX check rejected three files in `cmake/fixtures/spdx`. From that directory, passing `-DROOT=/proc/self/cwd` made the same check exit 0 with `0 files have their SPDX line`. At `580d736`, both spellings rejected all three files. The new `find` invocation does not descend through a symbolic link supplied as its starting path. [Archive listing](<repo>/cmake/ImceSourceFiles.cmake:103)
2. **A trailing slash defeats bookkeeping pruning.** The existing `unsafe-bookkeeping` fixture passed with two files checked. Appending `/` to the same root made it fail on the excluded `a;b.jsonl` and `run[.log`. Resolve the archive root once before constructing the prune patterns and running both searches. Add regression tests for both root spellings. [Prune patterns](<repo>/cmake/ImceSourceFiles.cmake:75)
3. **Directory bindings miss names present only in the Git index.** I added `docs/notes[1].md` to an in-memory index while leaving the working tree untouched. SPDX went from passing on 47 files to failing, while all 24 `tested_inputs` and all 24 `tested_plain` hashes in CI-33 still matched. This occurs under the bound `docs` directory, outside the two scope-noted exceptions. Filter absent working-tree entries before validating their names, and retain the rejection for unsafe names present on disk. [Filename validation](<repo>/cmake/ImceSourceFiles.cmake:115) · [Directory hashing](<repo>/tools/imce_os/model.py:329)

A1, A2 and A4 have supporting evidence. All four GCC 15 and Clang 21 debug and release runs passed 120 tests, retaining all 113 prior tests. Both CMake 3.25 runs passed 78 layering checks. All eight CI jobs passed at `d0c0642`, and disabling `-Werror` produced the expected fixture failure. All 11 vendored files matched upstream `8a7dcba` byte for byte, and `NOTICE` attributes them.

I verified the ten cited non-review records’ source hashes, declared input hashes, claim specifications and CTX-OS manifest bindings. The round-54 commands and configurations match the earlier failures. The committed range stayed within CTX-BUILD’s outputs and records and changed no layer dependencies or engine behavior.

VERDICT: return