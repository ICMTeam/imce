SUBJECT: defcf0cc5d52720d4d2c66615a78513e18bf8068a5754fe7271c98c65098b8fa

Reviewer: codex (codex exec --sandbox read-only, given AGENTS.md and the brief; it wrote none of the node). Local paths are shortened to <repo>.

**CTX-BUILD requires return for A3 and evidence freshness.**

1. **A quoted, index-only name changes SPDX while every recorded hash still matches.** SPDX passed on 47 files. I added only `docs/notes"1.md` to an in-memory Git index, leaving the working tree untouched. SPDX then exited 1. All 24 `tested_inputs` and all 24 `tested_plain` hashes in `EVD-BUILD-CI-36` still matched. The documented quoted-name exception causes this because it emits the name before checking whether the file exists. `docs` is a bound directory, so neither scope-noted exception covers this case. Filter Git’s NUL-delimited names by on-disk file type before rejecting unsupported names, and test both an existing quoted name and the same name after deletion. [Git listing](<<repo>/cmake/ImceSourceFiles.cmake:99>) · [Directory hashing](<<repo>/tools/imce_os/model.py:252>)

2. **Physical root resolution can select a different tree.** With `-DROOT=-`, changing only `OLDPWD` switched SPDX from passing on two licensed files to failing on an unlicensed source in another fixture. `cd -P --` still gives `-` its shell meaning. Also, `p=$(pwd -P)` strips every trailing newline, so a directory whose name ends in a newline can resolve to its sibling. Handle relative roots literally and preserve the physical pathname before choosing the listing mode. [Root resolution](<<repo>/cmake/ImceSourceFiles.cmake:43>)

Archive mode also runs `find` twice. The searches share a prune expression, but the unsafe-name check and the listing observe the tree in separate traversals. [Unsafe-name search](<<repo>/cmake/ImceSourceFiles.cmake:132>) · [File listing](<<repo>/cmake/ImceSourceFiles.cmake:152>)

The evidence supports A1, A2, and A4. All four GCC 15 and Clang 21 debug and release runs passed 134 tests. Both CMake 3.25.2 runs passed 78 layering checks. All eight CI jobs passed at `5a49e99`, and disabling `-Werror` produced the expected fixture failure. I matched all 11 vendored files to upstream `8a7dcba` and verified the attribution in `NOTICE`. [CPU results](<<repo>/research/evidence/files/CTX-BUILD/a1-gcc-15-59.log:307>) · [Layering results](<<repo>/research/evidence/files/CTX-BUILD/layering-cmake-3.25-r60.log:203>) · [Attribution](<<repo>/NOTICE:25>)

All ten cited non-review records matched their source hashes, declared path hashes, claim specifications, and CTX-OS manifest. The reruns matched the earlier failures’ commands and configurations. The committed range stayed within CTX-BUILD’s outputs and records, retained the earlier tests, and preserved the layer and engine invariants. I modified no files.

VERDICT: return