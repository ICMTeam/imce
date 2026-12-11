SUBJECT: 67ffc9edcbe398f4db1bbca3c99aafe80dfaeb8cfccc61535ad2c9f642cbd3d6

Reviewer: codex (codex exec --sandbox read-only, reasoning effort high; it wrote none of the node). Local paths are shortened to <repo> and <home>.

**BLOCKING — The fixture can delete paths it never created.** `listing.not_git` creates its tree under `/tmp`, but cleanup also passes seven build-tree paths to `rm -rf`. I confirmed the arguments in a read-only trace. If a developer has saved a file at `build/cpu-debug/cmake/tests/listing-not_git-git.sh`, running that single CTest case deletes it and can still report success. The final absence check treats that deletion as successful cleanup. [Cleanup list](<repo>/cmake/tests/ImceUnsafeNameTree.cmake:112) · [Temporary directory creation](<repo>/cmake/tests/ImceUnsafeNameTree.cmake:137) · [Deletion and verification](<repo>/cmake/tests/ImceUnsafeNameTree.cmake:314)

Track the roots and sibling paths each case actually creates. For `not_git`, remove only the directory returned by `mktemp`. Keep the separate removal of the unmatched `[` path within `bracket_root`, and retain the `EXISTS OR IS_SYMLINK` check for each owned path. A regression test should leave a sentinel sibling intact while confirming that the case’s own tree and links are gone.

**NON-BLOCKING — Claim status.** I found no additional regression in PRESETS, LAYERS, CHECKS or NOTICE since `71a6a7a`. The cleanup covers every path the registered cases create, and its absence check catches dangling links. At reviewed commit `7d6dd0d`, the brief reports stale evidence for all four claims after the CTX-OS re-glue. Round 81/82, NOTICE-29 and CI-44 had no committed records at that subject, so their outcomes remain unverified.

VERDICT: return
