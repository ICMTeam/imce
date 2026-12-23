SUBJECT: 92414eab6788635226a0603f9b0fe53c8d61644db022093c4cde59637c627065

Reviewer: codex (codex exec --sandbox read-only, reasoning effort medium; it wrote none of the node). Local paths are shortened to <repo> and <home>.

## Findings ledger

| Previous finding | State | Assessment |
|---|---|---|
| F1 — Per-capability test coverage | Fixed | The production inventory excludes unstaged deletions. The Git-backed regression exercises that behavior. |
| F1 — CMake test registrations | Open | The previous counterexample is fixed. Escaped characters in unquoted arguments can still expose commented-out registrations. |
| F2 — Algebra ownership | Fixed | Correct ownership is retained. |
| F3 — Backend targets | Fixed | Krylov's CUDA target and acceptance-derived checks remain intact. |
| F4 — Split-word coverage | Fixed | The containment check and mutant remain intact. |
| F5 — Provenance coverage | Fixed | Required findings remain present. |
| F6 — Sobol direction numbers | Fixed | The dataset distinction and exclusion remain explicit. |
| F7 — Baseline decision uniqueness | Fixed | The coverage and disjointness distinction remains correct. |
| F8 — Provider ownership and FFTW | Fixed | Ownership and release restrictions remain checked. |
| N1 — Unclosed CSV file | Fixed | The context manager remains in place. |
| N2 — Manifest header | Fixed | Multiple capabilities per owner remain permitted. |
| Review 9 finding 4 — Exact-file assertion | Fixed | The claim permits files and disjoint directories. |
| Review 9 finding 5 — Historical MdeCpp licence | Fixed | The previously reviewed findings are unchanged. |
| Review 9 non-blocker — Root provenance filenames | Fixed | The corrected predicate remains intact. |
| Review 9 non-blocker — Fixture exclusion | Fixed | The fixture retains its test-source filename. |
| Review 13 non-blocker — Direct device wording fixture | Open | CUDA inference remains exercised through cuBLAS. |
| Review 13 — Separate semantic inventory | Withdrawn | The narrowed claim explicitly assigns semantic associations to independent review. |

## Blocking finding

### 1. F1 — An escaped quote can expose a commented-out CMake registration

`tests/capabilities/check_capabilities.py:132–158,172–173`  
`tests/capabilities/test_check_capabilities.py:266–290`  
`research/claims/CLM-SCOPE2-MANIFEST.yaml:23–30`

**Failing scenario.** Use the following valid `tests/CMakeLists.txt` as a glued owner's sole candidate test source.

```cmake
set(x \")
#[[
add_test(NAME m COMMAND m)
]]
```

CMake permits an escaped double quote in an unquoted argument. The `set` command therefore assigns a literal quote, and the remaining three lines form a bracket comment. There is no uncommented registration.

The new scanner processes the backslash as an ordinary character at lines 156–158. It then treats the escaped quote as the opening of a quoted argument at line 144. With no subsequent quote, it copies the remainder of the file unchanged, including the commented-out `add_test` line. `ADD_TEST.search` accepts that line.

The same omission affects escaped `#` characters. For example, `set(x \#[[)` followed by a genuine registration causes the scanner to consume the registration as part of an apparent bracket comment.

Both cases follow the unquoted-argument and escape-sequence grammar documented in the installed CMake 4.4 language manual. They require no interpretation of whether a registered test actually executes.

**Fix.** Recognize escape sequences in unquoted arguments before interpreting their escaped characters as comment or argument delimiters. Recognize bracket arguments at argument boundaries. Add the first example as a negative mutant and the escaped-hash example as a positive mutant.

## Non-blocking findings

- `tests/capabilities/test_check_capabilities.py:240–247` still lacks a direct `Device-resident PCG` fixture. The existing matcher and committed Krylov entry agree.
- The previous CMake counterexample, matching bracket delimiters, and quoted and bracket argument examples are now covered correctly.

## Evidence and scope

The generated brief matches the requested HEAD and review subject. I reviewed the single incremental commit, its message, the complete committed diff, the relevant checker and test code, both claims, and the new evidence records.

All five added evidence-file SHA-256 digests match their records, including the previous review. The recorded test-input digests agree with the reviewed content. The recorded CTest result reports three passing tests, the separate mutant result reports 67 passing tests, and the port-map result names the expected three reference pins. The escaped-argument counterexamples are absent from those tests.

The changes stay within the node's declared outputs and research records. I found no weakened existing test, additional A2 defect, unsound evidence record, layer violation or engine-invariant violation.

This was a read-only review. I did not build the project or run CTest.

VERDICT: return
