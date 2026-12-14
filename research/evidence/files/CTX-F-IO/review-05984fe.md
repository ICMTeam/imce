SUBJECT: 11a9c34ed946d4ffde7f5d9babedb79d26c04fd23320b81c04ab3ff05bdb4dff

Reviewer: codex (codex exec --sandbox read-only, reasoning effort high; it wrote none of the node). Local paths are shortened to <repo> and <home>.

**Blocking findings**

- `foundation/io/src/json.cc:699` — The pinned lexer treats a raw NUL as EOF. `std::string_view("1\0x", 3)` therefore succeeds, contradicting CLM-IO-JSON. Reject raw NUL bytes before parsing and test trailing garbage after NUL.
- `foundation/io/src/json.cc:168` — The SAX parser uses `strtod`, which observes the current rounding mode. Under `FE_DOWNWARD`, `0.1` loses a bit on round trip and `1e309` can become a finite value. Ensure nearest rounding during parsing, restore the caller’s environment, and test directed rounding.
- `foundation/io/src/json.cc:649–652` — `reserve` can invalidate a key view obtained from a substring of `KeyAt()`. The subsequent search reads dangling storage. Search using the already copied `member.key`.
- `foundation/io/src/json.cc:623,642,653` — Appending or setting a container into itself moves its storage into its own child, creating an unreachable ownership cycle. Reject `this == &value` before mutation and test both operations.
- `foundation/io/src/file.cc:38` — An embedded NUL in a filesystem path silently selects its prefix, potentially truncating another file. Reject embedded NULs before `fopen`.
- `foundation/io/src/file.cc:158,176` — Positive byte counts can accompany stream errors. Checking only zero counts can lose the original error and its `errno`. Check `ferror` after both transfers and preserve the native error.
- `foundation/io/tests/sha256_test.cc:91–109` — The split test advances by 7 and 31, contradicting the claim of every split. Both split and reset tests derive expected digests from the implementation, violating rule 2. Enumerate every split and use independent digest constants.
- `foundation/io/tests/json_test.cc:120–144,258–275` — The six integer cases do not each check both accessor values or their precise overflow codes. The depth test also derives its boundary from the implementation. Add independent expectations for both accessors and explicitly check the promised limit of 256.

**Non-blocking**

- `foundation/io/src/json.cc:242–256` and the public headers need the prescribed single-line suppression and Doxygen group formatting.
- `foundation/io/tests/file_test.cc:260–263`, `json_test.cc:280` and `sha256_test.cc:123` use predictable shared temporary paths. Use unique scratch directories to prevent concurrent-run collisions.
- `foundation/io/src/sha256.cc:219` should explicitly reject files reaching the documented SHA-256 length limit.

Scope, attribution, dependency pinning, layer boundaries, UTF-8 validation, duplicate detection and SHA-256 padding otherwise look sound by inspection. No existing tests were weakened. No build, configuration or tests were run.

VERDICT: return
