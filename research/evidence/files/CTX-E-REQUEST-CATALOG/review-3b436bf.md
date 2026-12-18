SUBJECT: 49eb0612b323de5a564b55675447768d0e3709acb7523d72621607313f01c865

Reviewer: codex (codex exec --sandbox read-only, reasoning effort high; it wrote none of the node). Local paths are shortened to <repo> and <home>.

Both blocking findings are fixed.

- `engine/request/include/imce/engine/request/request.h:27–29` correctly scopes the length rule to exactly ordered intervals.
- `engine/request/tests/semantic_test.cc:220–232` independently checks both schema violations and excludes semantic reasons. The updated claim accurately describes the test.

Both previous non-blocking findings are also fixed. No new blocking defects, weakened tests, scope violations or layer regressions found.

**Non-blocking:** The catalog file-type error branch at `engine/catalog/src/catalog.cc:567–573` lacks a dedicated regression test.

Read-only incremental review of `3b436bf`. The evidence round remains pending.

VERDICT: accept
