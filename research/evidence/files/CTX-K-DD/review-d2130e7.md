SUBJECT: e4b39ec91a571c9e6cc46df9ccbc39aa9d8a760f78224a0abec8b35d7cc1fea0

Reviewer: codex (codex exec --sandbox read-only, reasoning effort medium; it wrote none of the node). Local paths are shortened to <repo> and <home>.

## Findings ledger

| Previous finding | State | Assessment |
|---|---|---|
| 1. Weakly anchored matrices classified as floating | Fixed | The header and claim now state a valid sufficient condition for pinned-solve exactness. |
| 2. Reachable singular \(G^TG\) | Fixed | The singularity regression and named numerical failure remain intact. |
| 3. Right-hand side overlapping the report | Fixed | Both live-member overlap regressions remain intact. |
| 4. Writable assembled matrix | Fixed | The copy implementation and regression remain intact. |
| 5. Asymmetric Schwarz fixture | Fixed | The symmetry correction and bitwise checks remain intact. |
| 6. Dependent dense references | Fixed | Independent assembly, partition and floating references remain intact. |
| 7. SolveFeti preconditioner selection | Fixed | Independent first-step residual checks remain intact. |
| 8a. Incomplete operand snapshots | Fixed | All three R8 operands now have before-and-after snapshots, including the zero-row CSR with one stored offset. |
| 8b. Invalid object lifetimes in solve snapshots | Fixed | The report remains a separate live object. |
| 9. Nondiscriminating recovery overlap | Fixed | Independent overlap cases remain intact. |
| 10. NaN comparisons and transpose equality | Fixed | The previous corrections remain intact. |
| 11. Allocation before impossible coverage refusal | Fixed | The early coverage bound and large-order regression remain intact. |
| 12. Floating precondition excludes iteration fixture | Fixed | Independent margin checks remain intact. |
| 13. Unconditional successful-solve claim | Fixed | The residual guarantee remains conditional on success. |
| 14. Unconditional moved-from guarantee | Fixed | The qualification and zero-alpha regressions remain intact. |
| 15. Overlapping anchoring thresholds | Fixed | The disjoint thresholds and three-way wide-star regression remain intact. |
| 16. Floating-fixture verification overclaimed | Fixed | Per-index comparisons remain intact. |
| 17. Single-condition refusal claim | Fixed | The R5 test comment now agrees with the claim’s validation-precedence exceptions. |
| 18. Rounding guarantee after capping the floating threshold | Fixed | The header and claim explicitly acknowledge that rounding can put an exactly singular matrix in the ambiguous band. |

No new blocking findings.

## Assessment

Paths below are relative to `kernels/algebra/decomposition/`. Claim references are to `research/claims/CLM-DD-METHODS.yaml`.

- **Pinned solve.** `include/imce/kernels/algebra/substructuring.h:41–46`, claim lines 32–35. Symmetry and \(K_s1=0\) imply \(1^TK_s=0\). With a zero-sum load, satisfaction of the retained equations therefore implies satisfaction of the omitted equation. The nonsingularity qualification is appropriate. The previous counterexample no longer contradicts the statement.
- **Operand preservation.** `tests/substructuring_test.cc:268–280`, `tests/decomposition_test_support.h:127–147`. Each R8 refusal checks `kShape` and compares its operand against an independently captured snapshot. The zero-row case explicitly verifies the stored offset’s presence. A mutation of the nonsquare matrix’s value or the zero-row matrix’s offset would be detected.
- **Rounding and classification.** `include/imce/kernels/algebra/substructuring.h:30–38`, claim lines 26–32. The revised wording agrees with the stored-order accumulation in `src/substructuring.cc:225–245`. The previous weighted-star counterexample illustrates the documented limitation. The existing wide-star test continues to discriminate all three classifications.
- **Acceptance A1.** The Schwarz, balancing, FETI, independent-reference and iteration-count checks remain in place. The incremental changes preserve their assertions and tolerances. The documentation sweep removes unsupported generalisations without removing an acceptance requirement.
- **Scope and invariants.** The changes are confined to the declared output and the node’s research records. Production executable code is unchanged. I found no new layer, dependency or engine-invariant violation.

## Non-blocking observations

- The committed `EVD-DD-REVIEW-4` report matches its recorded SHA-256, subject, reviewed commit and failing verdict.
- The claim remains proposed with `evidence: []`. The reported development reruns have no committed passing evidence in this range. Fresh passing test and integration evidence covering `kernels` and `kernels/algebra` remains necessary before gluing.
- The default brief command exceeded its 60,000-character limit. Regeneration with `--limit 90000` produced the requested review subject.
- I reviewed the committed range `d7835728763c..d2130e75b0d2`, including both commit messages, without building the project or running tests.

VERDICT: accept
