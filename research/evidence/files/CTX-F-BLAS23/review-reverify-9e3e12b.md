SUBJECT: be4c47adab9672e020ae4e9f7663ce32dfb9ac920188a42fa7d7072f3ed5c2eb

Reviewer: codex (codex exec --sandbox read-only, reasoning effort medium; it wrote none of the node). Local paths are shortened to <repo> and <home>.

## Findings ledger

| Previous finding | State | Assessment |
|---|---|---|
| 1. Provider parity inputs | Fixed | All 16 generators retain their per-path seeds. |
| 2. Empty matrices | Fixed | Leading dimension normalization and empty-array tests remain intact. |
| 3. Storage-size overflow | Fixed | Safe comparisons and boundary tests remain intact. |
| 4. Zero-alpha non-reading | Fixed | Poisoned inputs and provider bypass remain intact. |
| 5. Missing x comparison | Fixed | `CheckSymmetricMv` compares the complete stored x image. |
| 6. Dangling captures | Fixed | `kOne` retains static storage duration. |
| 7. Ambiguous shape tests | Fixed | The corrected GEMV and GEMM fixtures remain intact. |
| 8. Hermitian diagonal semantics | Fixed | Real diagonal arithmetic and NaN sentinel coverage remain intact. |
| 9. Device coverage description | Fixed | The claim distinguishes numerical and refusal paths accurately. |
| Prerequisite record blocker | Open | Both direct prerequisites have reopened for re-verification. This affects glue readiness. |
| cuBLAS handle retention | Open | Unchanged, non-blocking. |
| Parity padding traversal | Fixed | `ExpectMatrixNear` still traverses every stored row through `ld`. |
| Review 2.1. Default provider masked | Fixed | The guard saves and restores the incoming selection. |
| Review 2.2. Single-extent claim | Fixed | The claim retains its corrected scope. |
| Review 2.3. Finite Hermitian sentinels | Fixed | Stored imaginary components remain NaN, with independent expectations for writes and early returns. |
| Review 2.4. Unsupported vendor observation | Fixed | The claim retains its corrected wording. |
| Review 2. Complex padding comparison | Fixed | Both complex components are checked individually. |
| Review 3. Stale Hermitian diagonal comment | Open | The comment still describes the stored imaginary component as 7. |

## New blocking findings

None.

## Non-blocking findings

- `foundation/linalg/blas23/tests/blas2_test.cc:547` still describes the stored Hermitian diagonal as having imaginary part 7. Distinguish the integer reference representation from the stored NaN sentinel.
- `foundation/linalg/blas23/src/blas23_cublas.cc:94–105` retains a thread-local cuBLAS handle without destruction. Repeated short-lived worker threads can accumulate resources.

## Incremental review

I reviewed the committed range `fb9e4533a290..8632cdd39e13`, its commit messages, the generated brief, the affected specifications and records, and the BLAS23 implementation and tests relevant to the previous findings.

**A1 remains covered.** The node's output tree and acceptance text are unchanged. Both claim specifications are semantically unchanged. The exact numerical tests retain their independent reference definitions, routine and scalar-type coverage, option coverage, and operand comparisons. No BLAS23 test was weakened.

**Changed inputs.** The cuBLAS entry in `docs/dependencies.json` is unchanged. The four additional provider entries introduce no conflicting BLAS23 requirement. ADR 0016 retains the cuBLAS ownership, option, default and fallback implementation. Its revised cuSPARSE ownership and explanation of the Node column are consistent with BLAS23. Neither BLAS23 claim depends on the capability manifest or its checks. The narrower CTX-SCOPE-2 exports therefore preserve the relevant contract.

**Records and scope.** I verified the source hashes of the six previous execution records and accepting review against their archived files at `e107e41`. Their recorded outcomes agree with those files. The subsequent repository-wide raw-output migration preserves the evidence records. The incremental changes introduce no BLAS23 ownership violation, layer violation or engine-invariant regression.

**Glue readiness.** At the reviewed commit, CTX-F-LINALG and CTX-F-SCALARS are active, both BLAS23 claims are stale against `docs/dependencies.json`, and fresh integration evidence is outstanding. The previous results establish the historical outcomes only. This acceptance covers the current review subject and does not certify the pending execution round or authorize glue before its prerequisites and evidence requirements are satisfied.

I did not build the project or run tests.

VERDICT: accept
