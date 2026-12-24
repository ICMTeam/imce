SUBJECT: ce42ed33c973ae1b0ce3c236bd9edb65ac6dcf577cd16bb61a1d53340bd99f7c

Reviewer: codex (codex exec --sandbox read-only, reasoning effort high; it wrote none of the node). Local paths are shortened to <repo> and <home>.

## Blocking findings

Paths below are relative to `foundation/sparse/` unless otherwise indicated. Header names refer to `include/imce/foundation/sparse/`.

1. **A1 — The factories can produce invalid matrices.** `sparse_formats.h:408–410,447–449`. Passing the same array as both index arguments validates it twice and moves it twice. For example, `MakeCoo(1,1,p,p,v)` with `p=[0]` and `v=[1]` succeeds with an empty column array. Likewise, `MakeCsr(1,3,p,p,v)` with `p=[0,2]` and two values succeeds with empty indices. Subsequent operations can dereference null. Reject identical structural array arguments before moving anything and test all three factories.

2. **A1 — `ToDense` can destroy its input and return an incorrect result.** `sparse_conversions.h:484–497`. Reshape the values of a fully populated 1×1 CSR matrix containing 7 into a 1×1 output view. The routine clears the value before reading it, returns success and produces zero. This contradicts the conversion contract and the claimed overlap refusal. Check output overlap before writing and test that refusal preserves the matrix.

3. **A1 — Valid sparse dimensions cause signed overflow.** `sparse_conversions.h:87` and `sparse_internal.h:359,420`. An empty COO matrix with one row and `INT64_MAX` columns needs no large input allocation, yet conversion evaluates `keys + 1`. Transposing an empty CSR matrix of those dimensions similarly evaluates `major + 1`. Both overflow signed `index_t`. Use checked addition before allocation, propagate `kOverflow`, and cover these cases.

4. **A2 — The published product bound is false as written.** `sparse_blas.h:37–43`, `tests/device_parity_test.cc:187–190`, `research/claims/CLM-SPARSE-DEVICE.yaml:9–13` and `research/interfaces/sparse.json:51`. The header defines `y_r` as the exact result, while the test uses the initial output in the right-hand side. For an empty float row, initial `y=1+2^-23` and `beta=3/64`, the rounding error is approximately `1.86e-9`, exceeding the published bound of `7.86e-10`. The test's bound is `1.68e-8`. Distinguish initial and exact output explicitly in all three statements, retain the applicability conditions in the claim, and add this regression case.

5. **A1 — The unit diagonal is read despite the documented convention.** `sparse_blas.h:114,877–883`. A unit-diagonal solve unconditionally loads every stored diagonal value into `pivot`. The NaN test passes because the final expression discards `pivot`. Guard the load with `!unit`. Also clarify the scope of the claimed Reference BLAS zero-factor conventions, since the solve currently evaluates `alpha * b` even for zero alpha.

6. **A1 — The exact sparse comparisons silently truncate incorrect results.** `tests/sparse_test_support.h:281–289,294–339`. `ExactOf` converts computed components to integers before comparison. A computed value of `3.5` passes an expected value of `3`, and an erroneous `0.5` passes an expected explicit zero. This affects conversions, addition, multiplication and transposes. Compare the original scalar components directly with the exactly representable expected integers, or verify exact representability before conversion.

7. **A1 — Two copy expectations depend on the routine being tested.** `tests/formats_test.cc:278,288` and `tests/sparse_test_support.h:273–279`. Both sides of the CSC and COO comparisons call `ToSpace` through `EntriesOf`. An idempotent corruption during copying can therefore affect both sides equally. Compare against hand-stated entries or independently captured source arrays, including the duplicate COO entries.

8. **A1 — The convention and refusal tests establish less than the claim.** `tests/sparse_blas_test.cc:159–162,292–296,438–472,489–542`, `tests/conversions_test.cc:318–322,369–372` and `research/claims/CLM-SPARSE-FORMATS-BLAS.yaml:27–34`. The alpha-zero, beta-one calls reuse outputs already overwritten with finite results and inspect only one element. They never exercise the claimed NaN output. Many refusals check only the status, so writing an output before returning an error would pass. Mixed-space SpMM and invalid-policy SparseMultiply are also absent. Initialize and verify the full outputs for these cases, check preservation after each claimed refusal, and describe NaNs in an unchanged output as preserved.

9. **A2 — The unit-diagonal test matrices are not diagonally dominant as claimed.** `tests/device_parity_test.cc:339–369,413–415,460–464` and `research/claims/CLM-SPARSE-DEVICE.yaml:18–20`. The generator constructs a dominant stored diagonal, then the unit solve replaces it with one without scaling the strict triangle. For seed 33, the real lower-unit case has strict-row magnitude sum approximately `1.25081` in zero-based row 16. Scale the strict entries for unit cases and assert dominance independently, or accurately describe the cases in the claim.

10. **The interface check does not enforce its stated empty-provider condition.** `cmake/check_interface.cmake:57–61`. A nonempty array such as `["OFF"]` passes because CMake evaluates the resulting string as false. Check the JSON array length explicitly and add a mutant for this case.

## Non-blocking findings

- **cuSPARSE remains an unresolved scope discrepancy.** A1 and A2 do not explicitly require that provider, so its absence alone does not determine this verdict under the requested blocking bar. However, `docs/decisions/0016-numerical-providers.md:55,120–122` explicitly assigns it to this node with a parity test, and `docs/capabilities.yaml:233–242` agrees. The ownership rationale is incorrect. `docs/OS.md:84–87` permits this node's own entry in `docs/dependencies.json`. Implement the provider or reconcile the recorded scope.
- `sparse_blas.h:259–261` can overflow the squared complex denominator even for a representable quotient. The stated bound excludes such intermediate overflow. A scaled quotient would improve robustness.
- `CMakeLists.txt:41` names a nonexistent `sparse_reference.h`. The actual shared test support is `sparse_test_support.h`.

## Review coverage

The brief matches HEAD `864dcfd9df87`. Both commits and all 22 changed paths were reviewed. Changes are confined to the declared outputs and the node's own records. No existing test was weakened. The layer dependencies and engine invariants are preserved. There were no previous findings.

The committed claims are proposed, with evidence collection still underway. The available GCC debug log shows the sparse tests passing. The complete CPU and CUDA evidence round was unavailable for verification. No build or test was run during this review.

VERDICT: return
