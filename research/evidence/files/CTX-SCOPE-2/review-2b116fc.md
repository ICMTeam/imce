SUBJECT: d99eb8a5bc09c8b11f6a370c22edba7ee233c2da68e6a01ca920c97e4088529c

Reviewer: codex (codex exec --sandbox read-only, reasoning effort medium; it wrote none of the node). Local paths are shortened to <repo> and <home>.

## Findings ledger

| Previous finding | State | Assessment |
|---|---|---|
| F1 — Per-capability test coverage | Fixed | The inventory and deletion regression remain intact. |
| F1 — CMake test registrations | Open | Both escaped-character examples are fixed. Other valid CMake inputs still expose commented-out registrations. |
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
| Review 13 non-blocker — Direct device wording fixture | Fixed | The new assertion explicitly exercises `Device-resident PCG`. |
| Review 13 — Separate semantic inventory | Withdrawn | The claim assigns semantic associations to independent review. |
| New — Review 17 evidence binding | Open | The failed review record binds the repaired checker and claim specification to the earlier report. |

## Blocking findings

### 1. F1 — Make-style variable references break argument boundaries

`tests/capabilities/check_capabilities.py:161–176`  
`tests/capabilities/test_check_capabilities.py:268–304`  
`research/claims/CLM-SCOPE2-MANIFEST.yaml:23–30`

**Failing scenario.** Use this valid `tests/CMakeLists.txt` as a glued owner's sole candidate test source.

```cmake
set(x a$(v)[[)
#[=[
]])
add_test(NAME m COMMAND m)
]=]
```

The `cmake-language(7)` section on legacy unquoted arguments specifies that `$(v)` belongs to the surrounding argument. Consequently, `a$(v)[[` is one unquoted argument. The remaining lines form a bracket comment.

The tokenizer interprets the parentheses of `$(v)` as nested argument delimiters. The closing parenthesis sets `arg_start` to true, so the following `[[` opens a spurious bracket argument. Its apparent closing `]]` consumes the genuine comment opener. The next `)` ends the invocation, exposing `add_test` as a top-level command.

I independently confirmed with installed CMake 4.4.4 in script mode that this input parses successfully and assigns the literal value `a$(v)[[`.

**Fix.** Recognize legacy make-style variable references as part of the unquoted argument. Preserve the argument boundary across the reference. Add the example above as a negative mutant and `set(x a$(v)[[)` followed by a genuine registration as a positive mutant.

### 2. F1 — Python whitespace and newline handling differ from CMake

`tests/capabilities/check_capabilities.py:145–150,159–160,174–176,193`

**Failing scenario.** In the preceding example, replace the first line with the following, where the character between `a` and `[[` is U+00A0, a nonbreaking space.

```cmake
set(x a [[)
```

CMake retains that character within the unquoted argument. Python's `isspace()` treats it as an argument separator, exposing the commented-out registration through the same incorrect bracket handling. I confirmed the literal argument value with installed CMake 4.4.4.

There is also a separate newline discrepancy. A file containing these exact bytes has no registration.

```python
b"# ignored\radd_test(NAME m COMMAND m)\n"
```

CMake treats the entire line as a comment. `Path.read_text()` translates the isolated carriage return to a newline, allowing the tokenizer to recognize `add_test`. I confirmed CMake's treatment in script mode.

**Fix.** Preserve original line endings when reading the source, normalize CRLF to LF, and use CMake's explicit space, tab and newline characters for argument separation. Add negative mutants for both cases.

### 3. Review 17 records input hashes from the subsequent repair

`research/evidence/EVD-SCOPE2-REVIEW-17.yaml:6,16,21,26`  
`research/evidence/EVD-SCOPE2-CTEST-14.yaml:20,26`

The failed review correctly names commit `047b171d8057` and subject `92414eab…`. Its recorded checker digest and manifest claim specification, however, belong to the subsequent repair.

| Input | Reviewed content | Recorded in REVIEW-17 |
|---|---|---|
| `tests/capabilities` | `647598a4…` | `c646e9cc…` |
| Manifest claim specification | `4a675999…` | `e32782a9…` |

The previous CTest record binds the reviewed content and the same earlier subject. I verified that both values in REVIEW-17 instead match the current working tree through the repository's hashing functions.

**Failing scenario.** An audit using REVIEW-17's `tested_inputs` and `claim_specs` reconstructs the new tokenizer and revised claim, despite the attached report judging the previous comment stripper.

**Fix.** Preserve the immutable failed record. Record the discrepancy and its correct historical binding through the repository's evidence process. Record subsequent reviews before modifying the reviewed outputs or claim specifications.

## Non-blocking findings

The new regression comments at `tests/capabilities/test_check_capabilities.py:280,296` attribute the escaped-character examples to Review 14. They came from Review 17.

## Evidence and scope

The generated brief matches the requested HEAD and subject. I reviewed the single incremental commit, its message, the complete committed diff, the relevant checker and test code, both claims, and the evidence records.

All five added evidence-file SHA-256 digests match their records. The three new passing results have current tested-input and claim-specification digests. The recorded CTest result reports three passing tests, the separate mutant result reports 67 passing tests, and the port-map result names the expected three reference pins.

The changes stay within the node's declared outputs and research records. Existing mutants are retained. The new expected outcomes are independent of the checker. I found no additional A2 defect, weakened existing test, layer violation or engine-invariant violation.

This was a read-only review. I used isolated CMake script-mode syntax probes to verify the lexical counterexamples. I did not build the project or run CTest.

VERDICT: return
