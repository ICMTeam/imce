SUBJECT: d71ebeca792f92bc77e71ef3e6ac6602e4b575f16bade4aed7a2fc810a09d385

Reviewer: codex (codex exec --sandbox read-only, reasoning effort medium; it wrote none of the node). Local paths are shortened to <repo> and <home>.

## Findings ledger

| Previous finding | State | Assessment |
|---|---|---|
| F1 — Per-capability test coverage | Open | The Newton and dense-solver assignments are correct. Semantic assignment is explicitly reviewed. The new mechanical file-existence guarantee still fails for unstaged deletions. |
| F1 — CMake test registrations | Open | Ordinary comments and unrelated identifiers are rejected. The comment-removal algorithm still misclassifies valid CMake comments. |
| F2 — Algebra ownership | Fixed | Correct ownership is retained. |
| F3 — Backend targets | Fixed | Krylov includes CUDA, consistent with its owner's A2. The checker derives backend requirements from acceptance text. |
| F4 — Split-word coverage | Fixed | The single-occurrence containment check and mutant remain intact. |
| F5 — Provenance coverage | Fixed | The required findings remain present. |
| F6 — Sobol direction numbers | Fixed | The distinction between datasets and exclusion of MdeCpp's data remain explicit. |
| F7 — Baseline decision uniqueness | Fixed | The documentation retains the correct coverage and disjointness distinction. |
| F8 — Provider ownership and FFTW | Fixed | The existing implementation and release restrictions remain checked. |
| N1 — Unclosed CSV file | Fixed | The context manager remains in place. |
| N2 — Manifest header | Fixed | The description permits multiple capabilities per owner. |
| Review 9 finding 4 — Exact-file assertion | Fixed | The claim and header now permit files and disjoint directories. |
| Review 9 finding 5 — Historical MdeCpp licence | Fixed | Both revised findings agree with the historical Git objects and asc-cpp's provenance review. |
| Review 9 non-blocker — Root provenance filenames | Fixed | The predicate now checks provenance names before applying the root exemption. |
| Review 9 non-blocker — Fixture exclusion | Fixed | The fixture now has a test-source filename. |

## Blocking findings

### 1. F1 — A deleted listed test can still count as present

`tests/capabilities/check_capabilities.py:112–117,120–125,285–315`  
`tests/capabilities/test_check_capabilities.py:225–232`  
`research/claims/CLM-SCOPE2-MANIFEST.yaml:18–21`

**Failing scenario.** Delete `kernels/algebra/tests/newton_test.cc` from the working tree without staging the deletion. Run the manifest checker through its normal Git inventory path.

`git ls-files --cached --others --exclude-standard` still includes the indexed filename. `is_test_source()` accepts that filename without checking the filesystem. Consequently, both `present_files` and `mine` contain the missing file, satisfying the glued owner's checks.

The new mutant removes the filename from the synthetic inventory. It therefore bypasses the production inventory behavior that causes this failure.

This contradicts the narrowed claim that every listed path exists and removing a listed test file fails. It matters because `docs/OS.md` explicitly defines node results against the working tree.

**Fix.** Check actual file existence when constructing the production inventory, before deriving directories and test sources. Add a Git-backed regression fixture with an indexed test file deleted from the working tree without staging the deletion.

### 2. F1 — CMake comment removal can expose a commented-out registration

`tests/capabilities/check_capabilities.py:81–82,126–132`  
`tests/capabilities/test_check_capabilities.py:265–277`  
`research/claims/CLM-SCOPE2-MANIFEST.yaml:23–29`

**Failing scenario.** Use the following valid, comment-only `tests/CMakeLists.txt` as a glued owner's sole candidate test source.

```cmake
# Example of the opener #[[
#[=[
]]
add_test(NAME m COMMAND m)
]=]
```

The first line is an ordinary line comment. The remaining lines form a bracket comment delimited by `#[=[` and `]=]`. There is no uncommented `add_test(` line.

The checker processes bracket comments before line comments. Its regular expression starts at the `#[[` inside the first line comment and consumes through the standalone `]]`. This removes the real bracket-comment opener and exposes `add_test(NAME m COMMAND m)`, which the checker accepts.

This violates the revised lexical claim even without requiring CMake execution or semantic interpretation.

**Fix.** Scan comments in source order, respecting line-comment boundaries and matching bracket delimiters. Add the example above as a negative mutant. Include a positive case where bracket-like text inside an ordinary comment must leave a subsequent registration visible.

## Non-blocking findings

- `tests/capabilities/test_check_capabilities.py:239–246` exercises CUDA inference through `cuBLAS`. An explicit `Device-resident PCG` fixture would more directly protect the Krylov regression. The committed Krylov entry and current matcher agree.
- The narrowed F1 claim appropriately assigns semantic review of test associations to the reviewer. I found no incorrect assignment in the revised Newton and dense-solver entries. I am withdrawing the earlier demand for a separate semantic inventory under this revised scope.

## Evidence and scope

The generated brief matches the requested HEAD and subject. I reviewed both incremental commit messages, the committed diff, the claims, checker implementations, mutants, result records and relevant pinned Git objects.

The four new result-file SHA-256 digests match their evidence records. The recorded CTest result reports three passing tests, and the separate mutant record reports 66 passing tests. The port-map result names the expected three reference pins. These results do not cover the two counterexamples above.

The incremental changes stay within the node's declared outputs and research records. I found no weakened existing test, additional layer violation or engine-invariant violation.

This was a read-only review. I did not build the project or run CTest.

VERDICT: return
