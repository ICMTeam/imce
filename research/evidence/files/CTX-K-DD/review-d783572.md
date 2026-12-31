SUBJECT: 3f83628893575ac5ce6b403993f16afafea3d82c404945ccc83644dc37546211

Reviewer: codex (codex exec --sandbox read-only, reasoning effort medium; it wrote none of the node). Local paths are shortened to <repo> and <home>.

## Findings ledger

| Previous finding | State | Assessment |
|---|---|---|
| 1. Weakly anchored matrices classified as floating | Open | The numerical classification, isolated failure and Gram singularity are correctly qualified. The revised exactness statement makes a false necessity claim. |
| 2. Reachable singular \(G^TG\) | Fixed | The cycle regression and qualified nonsingularity argument agree. |
| 3. Right-hand side overlapping the report | Fixed | Both solves retain the live-member overlap regressions. |
| 4. Writable assembled matrix | Fixed | The independent-copy implementation and regression remain intact. |
| 5. Asymmetric Schwarz fixture | Fixed | The symmetry correction and bitwise checks remain intact. |
| 6. Dependent dense references | Fixed | Independent assembly and partition references remain intact. The floating reference now counts stored CSR entries. |
| 7. SolveFeti preconditioner selection | Fixed | The independent first-step residual checks remain intact. |
| 8a. Incomplete operand snapshots | Open | The empty CSR offset is now captured. The newly added R8 refusals omit matrix snapshots. |
| 8b. Invalid object lifetimes in solve snapshots | Fixed | The report remains a separate live object. |
| 9. Nondiscriminating recovery overlap | Fixed | The independent overlap cases remain intact. |
| 10. NaN comparisons and transpose equality | Fixed | The previous corrections remain intact. |
| 11. Allocation before impossible coverage refusal | Fixed | The early coverage bound and large-order regression remain intact. |
| 12. Floating precondition excludes iteration fixture | Fixed | Independent margin checks cover the iteration fixtures. |
| 13. Unconditional successful-solve claim | Fixed | The residual guarantee remains conditional on success. |
| 14. Unconditional moved-from guarantee | Fixed | The qualification and zero-alpha regressions remain intact. |
| 15. Overlapping anchoring thresholds | Fixed | The cap makes the regions disjoint for every width. The wide-star regression distinguishes all three classifications. |
| 16. Floating-fixture verification overclaimed | Fixed | Per-index comparisons cover the declared finite-element fixtures, including the single-substructure case. |
| 17. Single-condition refusal claim | Fixed | The claim now identifies the validation-precedence cases. One stale test comment remains. |
| 18. Rounding guarantee after capping the floating threshold | New | An exactly zero-row-sum graph Laplacian can exceed the capped floating threshold solely through ordinary double rounding. |

## Blocking findings

Paths below are relative to `kernels/algebra/decomposition/`. Header references abbreviate `include/imce/kernels/algebra/substructuring.h` to `substructuring.h`. Claim references are to `research/claims/CLM-DD-METHODS.yaml`.

### 1. The revised pinned-solve exactness statement asserts a false necessary condition

`substructuring.h:40–44`, `src/substructuring.cc:361–375,488`, claim lines 30–33.

The header and claim now say the pinned solve is exact **only when** \(K_s1=0\) and the load sums to zero.

Take \(e=2^{-52}\) and

\[
K_s=\begin{pmatrix}1&-1\\-1&1+e\end{pmatrix},
\qquad r=\begin{pmatrix}1\\-1\end{pmatrix}.
\]

This is a connected positive definite diffusion matrix with determinant \(e\). Its numerical classification is floating, although \(K_s1=(0,e)^T\ne0\).

Pinning the last unknown gives \(v=(1,0)^T\). Both equations hold exactly, including in double arithmetic.

The example can occur in a successful setup by sharing the second unknown with another substructure having local matrix \([1]\). The assembled matrix is positive definite.

Indeed, for this example the pinned solve is exact for **every** zero-sum load in exact arithmetic. The weak anchor lies entirely on the pinned unknown.

**Fix:** State the sufficient condition in both places. For example, “When \(K_s1=0\) and \(1^Tr=0\), the pinned solve also satisfies the omitted equation in exact arithmetic, provided the retained principal block is nonsingular.” Avoid asserting necessity.

### 8a. The new R8 refusals do not establish preservation of their matrix operands

`tests/substructuring_test.cc:262–270`, `tests/decomposition_test_support.h:127–147`, claim lines 122–129, 225.

The repaired `CsrBits()` correctly captures the actual CSR view lengths and contents, including a stored offset on a zero-row matrix.

However, the claim extends the unchanged-matrix assertion to every row of Table R, including the new R8. Both calls to `ClassifyAnchoring()` check only their returned status.

For example, an implementation that overwrites the nonsquare matrix's sole stored value before returning `kShape` would pass both R8 assertions. The empty operand is a temporary and cannot be inspected afterward.

**Fix:** Capture and compare `CsrBits(*wide)` before and after the nonsquare refusal. Give the empty operand a name and compare its snapshot as well. A zero-row CSR with a stored offset would exercise this guarantee more effectively alongside the default-constructed operand.

### 18. The capped threshold does not cover rounding for all exact zero-row-sum matrices

`substructuring.h:27–36`, `src/substructuring.cc:225–245`, `tests/substructuring_test.cc:215–260`, claim lines 25–30.

The revised header retains the assertion that \(\tau_{lo}\) covers rounding of an assembled matrix whose rows sum to exactly zero. The new cap invalidates that unconditional assertion.

Consider the weighted graph Laplacian of a star, with the centre numbered zero. Give its first \(2^{24}\) leaves weight \(2^{-53}\) and its last leaf weight \(3/2-2^{-29}\). The centre diagonal is exactly \(3/2\).

All weights and matrix entries are exactly representable. The matrix is symmetric positive semidefinite, connected, and has exactly zero mathematical row sums.

In the centre row, stored-order summation starts at \(3/2\). Each subtraction of \(2^{-53}\) is a halfway case that rounds back to \(3/2\) under round-to-nearest-even. The final subtraction leaves \(2^{-29}\).

The magnitude sum similarly loses the small terms and finishes at \(3-2^{-29}\). Consequently,

\[
r_s=\frac{2^{-29}}{3-2^{-29}}
>2^{-31}=\tau_{lo},
\qquad r_s<2^{-26}.
\]

`ClassifyAnchoring()` therefore returns `kAmbiguous` for this exact graph Laplacian. An anchored second substructure sharing the centre makes the global assembly positive definite if needed.

This counterexample uses in-domain inputs and ordinary rounding, with no intermediate overflow or underflow.

The new star regression uses exactly accumulated unit weights and cannot establish the broader rounding guarantee.

**Fix:** Keep the disjoint thresholds and qualify the rounding statement. Explain that the cap limits the permitted rounding margin and that sufficiently wide rows can put an exactly singular matrix in the ambiguous region. If universal coverage is intended, establish an appropriate summation error bound and test a rounding-sensitive construction.

## Non-blocking observations

- `tests/substructuring_test.cc:1292–1293` still says every other condition holds in each R5 case. The revised claim correctly identifies the exceptions. Update the comment to agree.
- The previous allocation observation concerning `CopyCsr()` remains unchanged.
- The committed `EVD-DD-REVIEW-3` report matches its recorded SHA-256, subject and failing verdict. The claim remains proposed with `evidence: []`. The reported development trials and mutations have no committed passing evidence in this range. Fresh test and integration evidence remains necessary before gluing.
- The changes stay within the node's output and research records. I found no new layer or engine-invariant violation and no weakening of the existing iteration or independent-reference checks.
- The default brief command exceeded its 60,000-character limit. Regeneration with `--limit 90000` produced the requested review subject.
- I reviewed the committed range `a6fc2b6f8960..d7835728763c`, including both commit messages, without building the project or running tests.

VERDICT: return
