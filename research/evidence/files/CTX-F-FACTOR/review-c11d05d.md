SUBJECT: bf632215d49484c24a8de8d90824f718163efb8dd689031f5dd06ba71b344e8d

Reviewer: codex (codex exec --sandbox read-only, reasoning effort medium; it wrote none of the node). Local paths are shortened to <repo> and <home>.

## Findings ledger

| Previous finding | State | Assessment |
|---|---|---|
| 1. SVD completion | Fixed | Completion algorithm and regressions preserved. |
| 2. Mixed-scale Jacobi | Fixed | Scaled normalization and orthogonality checks preserved. |
| 3. Exactly singular LU | Fixed | Reciprocal-condition checks preserved. |
| 4a. LU accuracy specification | Fixed | Normative Frobenius bound unchanged. |
| 4b. LU growth regression | Fixed | Normwise assertion preserved. |
| 5. Infinite solutions | Fixed | Overflow regressions preserved. |
| 6. Empty pivoted QR | Fixed | Zero-row handling preserved. |
| 7. Dense refusal preservation | Fixed | Individual operand snapshots preserved. |
| 8. Provider Cholesky threshold | Fixed | Equality and adjacent-value regressions preserved. |
| 9. Least-squares parity | Fixed | Independent solution and residual checks preserved. |
| 10. General eigenvalue parity | Fixed | Nonfinite rejection and matching regressions preserved. |
| 11. Other provider bounds | Fixed | Numerical checks preserved. |
| 12. Condition-number description | Fixed | Matrix families and condition measure remain distinguished. |
| 13. LP64 preflight | Fixed | All four accessible output elements remain checked. |
| 14. Missing sparse diagonal | Fixed | Structural validation still precedes provider selection. |
| 15. SpMM common order | Fixed | Both singleton-layout regressions remain intact. |
| 16. Sparse refusal and convention checks | Fixed | Previous checks preserved. |
| 17. Host scaling allocation | Fixed | Checked allocation preserved. |
| 18. Mixed-scale singular-value accuracy | Fixed | Individual relative-error checks preserved for both routines. |
| 19. Wilkinson permutation | Fixed | Identity pivots and separate interchange expectations preserved. |
| N1. Nonfinite dense inputs | Open | Previous out-of-domain limitation remains. |
| N2. Sparse scalar domain | Open | Constant-cost scalar-domain refusals remain absent. |
| N3. ADR 0016 selection | Open | Revised ownership leaves the separate cuSPARSE interface unchanged. |
| N4. LP64 discovery | Open | LAPACK integer ABI discovery remains unconstrained. |
| N5. Francis iteration limit | Fixed | Corrected iteration limit preserved. |
| N6. CUDA handle lifetime | Open | Thread-local handles still lack destruction. |
| Large leading dimension | Open | Address reservation failure can still skip the regression. |
| Growth regression sensitivity | Fixed | Maximum-residual and Frobenius assertions preserved. |
| 20. Componentwise LU assertion | Fixed | Each residual remains checked against its own row allowance. |

**New findings:** None.

## Blocking findings

None.

## Incremental verification

### LU underflow regression

`foundation/linalg/factor/tests/factor_test.cc:1126–1149`

Changing the exponent to `constexpr int kE` and removing the lambda capture preserves the test's numerical meaning. The lambda uses the integral constant expression by value, so no capture is required.

The independently specified matrix and right-hand side remain

\[
A=\begin{pmatrix}2^E&2^{-E}\\0&2^E\end{pmatrix},
\qquad b=\begin{pmatrix}0\\2^{-E}\end{pmatrix},
\]

with \(E=60\) for float and \(E=500\) for double. The second solution component remains \(2^{-2E}\), and the corresponding update \(2^{-3E}\) underflows in both tested types.

The pivot expectation, long-double residual evaluation and Frobenius bound at lines 1093–1123 remain unchanged. The Wilkinson componentwise assertion at line 1196 and maximum-residual assertion at line 1199 remain intact.

The recorded Clang failures `EVD-DEPS-IMCE-CLANG-20` and `-21` and subsequent passing result `-22` agree with the successive source corrections. No numerical assertion was weakened.

### Provider ownership and prerequisites

The revised documents and checker agree on the committed ownership relationship.

- `docs/capabilities.yaml:238–252` assigns the cuSPARSE capability and its test directory to CTX-F-FACTOR.
- `docs/decisions/0016-numerical-providers.md:55–66` assigns the provider and parity test to CTX-F-FACTOR while preserving CTX-F-SPARSE's module ownership.
- `research/contexts/CTX-F-FACTOR.yaml` declares CTX-F-SPARSE as a direct input and `foundation/sparse/cusparse` as an output.
- `tests/capabilities/check_providers.py:86–100,128–131` requires both upstream membership and strict directory containment for an extension.

The new negative fixtures independently exercise a sibling directory sharing the same prefix, removal of the module-owner input, and assignment of the provider to the wrong capability owner. These distinguish the relevant failure conditions.

The narrowed CTX-SCOPE-2 exports retain ADR 0016 and port map 2, consistent with the recorded lead decision. None of the three FACTOR claims names the capability manifest or its checker as a claim input.

## Acceptance and claims

| Acceptance | Incremental assessment |
|---|---|
| A1 — CLM-FACTOR-ROUTINES | Dense implementation and numerical contract unchanged. The revised LU test retains its original inputs, independent bound and failure sensitivity. |
| A2 — CLM-FACTOR-PROVIDERS | LAPACK and cuSOLVER interfaces, configuration, numerical bounds and parity tests unchanged. The revised ADR preserves their ownership. |
| A3 — CLM-FACTOR-CUSPARSE | Provider ownership now agrees across the ADR, capability manifest, context and test directory. Sparse implementation and independent parity checks remain unchanged. |

`docs/dependencies.json:13–16` retains all four required entries for LAPACK, cuSOLVER, cuSPARSE and OpenMP. Its content is unchanged across the reviewed range.

I found no new contradiction between the three proposed claims and the revised inputs, no weakened acceptance test, and no new layer, dependency or engine-invariant violation.

## Non-blocking findings

The six previously open non-blocking findings remain unchanged.

- **N1. Dense nonfinite inputs.** `foundation/linalg/factor/src/dense_factor.cc:858–893,967–995,1042–1072` retains the out-of-domain pre-write validation limitation.
- **N2. Sparse scalar domain.** `foundation/sparse/cusparse/src/sparse_cusparse.cc:524–605` retains the missing scalar-domain refusals.
- **N3. Provider selection.** The separate cuSPARSE entry points remain explicitly disclosed in `CLM-FACTOR-CUSPARSE`. The ADR ownership correction leaves the selection issue unresolved.
- **N4. LP64 discovery.** `foundation/linalg/factor/CMakeLists.txt:51` leaves the LAPACK integer ABI unconstrained.
- **N6. CUDA resources.** `foundation/linalg/factor/src/factor_cusolver.cc:56` and `foundation/sparse/cusparse/src/sparse_cusparse.cc:181` retain thread-local handles without destruction.
- **Large leading dimension.** `foundation/linalg/factor/tests/factor_parity_test.cc:938–943` permits a skip if virtual address reservation fails.

## Review coverage and evidence

The generated brief matches the requested subject and HEAD `c11d05dfb163649445c14faea4c659aeba65291b`.

I used review 5 at `0522f3f` as the previous ledger. Its supplied report matches the report committed in `c65c008` byte for byte, with SHA-256 `1565a5b5c74c6acf74803fdd675ec0235b064af47f4fc8eee93154a9dbf45b1e`.

I reviewed the incremental diff and commit messages, the changed source and capability checks, prerequisite re-verification records, and all three FACTOR claim specifications. The nine added prerequisite review records have matching report digests, subjects and verdicts. The failed rounds remain recorded.

The changes outside the FACTOR outputs concern the authorized prerequisite reopening and its research records. CTX-DEPS, CTX-SCOPE-2, CTX-F-SCALARS, CTX-F-EXEC-2 and CTX-F-LINALG have updated glue manifests. CTX-F-BLAS23 remains active at the reviewed commit despite its recorded accepting review.

All three FACTOR claims remain proposed. Review 5 still awaits evidence registration, and the fresh FACTOR test and integration results remain outstanding. This acceptance concerns the reviewed change. It does not establish those pending results or authorize treating the node as glued.

I ran no project build or tests.

VERDICT: accept
