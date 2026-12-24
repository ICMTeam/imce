SUBJECT: 384d46bde4df900002c452a6610322bb5c55606f99d6d384cc3aa4e8da69affb

Reviewer: codex (codex exec --sandbox read-only, reasoning effort medium; it wrote none of the node). Local paths are shortened to <repo> and <home>.

## Findings ledger

| Previous finding | State | Assessment |
|---|---|---|
| 1. Provider parity inputs | Fixed | All 16 generators still restart with identical seeds on each path. |
| 2. Empty matrices | Fixed | Leading dimension normalization and empty-array coverage remain intact. |
| 3. Storage-size overflow | Fixed | Safe comparisons and boundary tests remain intact. |
| 4. Zero-alpha non-reading | Fixed | Poisoned inputs and the provider bypass remain intact. |
| 5. Missing x comparison | Fixed | `CheckSymmetricMv` compares the complete stored x image. |
| 6. Dangling captures | Fixed | `kOne` retains static storage duration. |
| 7. Ambiguous shape tests | Fixed | The previously corrected GEMV and GEMM fixtures retain their isolated failures. |
| 8. Hermitian diagonal semantics | Fixed | Real diagonal arithmetic remains intact, with stronger sentinel coverage. |
| 9. Device coverage description | Fixed | The claim distinguishes numerical paths and refusal tests accurately. |
| Prerequisite record blocker | Fixed | Both prerequisite nodes have committed results, accepted reviews, seals and glue manifests. |
| cuBLAS handle retention | Open | Unchanged, non-blocking. |
| Parity padding traversal | Fixed | `ExpectMatrixNear` still visits every stored row through `ld`. |
| Review 2.1. Default provider masked | Fixed | The RAII guard saves the incoming selection and restores it on every exit. |
| Review 2.2. Single-extent claim | Fixed | The revised claim accurately describes disagreement in extents without promising isolation in every fixture. |
| Review 2.3. Finite Hermitian sentinels | Fixed | Stored imaginary components are NaN. Independent references expect zero on writes and original images on early returns. |
| Review 2.4. Unsupported vendor observation | Fixed | The revised claim removes the empirical assertion about vendor reads. |
| Review 2. Complex padding comparison | Fixed | `Same(value, NotANumber<T>())` checks both components individually. |

## New blocking findings

None.

## Non-blocking findings

- `foundation/linalg/blas23/tests/blas2_test.cc:547` still describes the stored Hermitian diagonal as having imaginary part `7`. The stored image now contains NaN. Update this comment to distinguish the stored sentinel from the integer reference representation.
- `foundation/linalg/blas23/src/blas23_cublas.cc:94–105` retains the thread-local cuBLAS handle without destruction. Repeated short-lived worker threads can accumulate resources.

## Incremental review

I reviewed the committed changes from `19a671960b69` through `fb9e4533a290`, all three commit messages, the generated brief, the affected tests and reference definitions, and the prerequisite records.

**A1 remains covered.** The exact numerical tests retain their routine, scalar-type and option coverage. The revised Hermitian fixtures preserve finite real components, exercise ignored imaginary components in full, band and packed storage, and distinguish early returns from diagonal writes. Expected values remain independent of the implementation. No acceptance test was weakened.

**Records and scope.** All 13 newly committed evidence records have matching source hashes and outcomes consistent with their recorded verdicts. The prerequisite failures remain recorded alongside their successful successors. Both renewed prerequisite reviews accept their respective subjects. The incremental changes respect output ownership, layer rules and engine invariants.

The BLAS23 execution evidence round remains pending at the reviewed commit. This verdict covers the requested review subject. It does not certify those forthcoming results or establish that the node is ready to glue.

I did not build the project or run tests.

VERDICT: accept
