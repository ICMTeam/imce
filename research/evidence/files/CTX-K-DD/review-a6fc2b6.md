SUBJECT: e52c917025050915fbfbc41a265dedf4498c9462740638a77457c998d81bcd70

Reviewer: codex (codex exec --sandbox read-only, reasoning effort medium; it wrote none of the node). Local paths are shortened to <repo> and <home>.

## Findings ledger

| Previous finding | State | Assessment |
|---|---|---|
| 1. Weakly anchored matrices classified as floating | Open | The original counterexample now receives the named refusal. Smaller genuine anchors remain classified as floating, invalidating guarantees in the revised header. |
| 2. Reachable singular \(G^TG\) | Fixed | The revised three-cycle regression covers both factories and all three solve variants, including unchanged \(b,x\). The header still contradicts this regression, as detailed below. |
| 3. Right-hand side overlapping the report | Fixed | Both solves retain the overlap check. The replacement tests use live report members. |
| 4. Writable assembled matrix | Fixed | The independent-copy implementation and scalar regression remain intact. |
| 5. Asymmetric Schwarz fixture | Fixed | The previous correction and bitwise symmetry checks remain intact. |
| 6. Dependent dense references | Fixed | The references continue to derive the partition and assembly independently. |
| 7. SolveFeti preconditioner selection | Fixed | The independent first-step PCG residuals distinguish all three selections on both fixtures. |
| 8a. Incomplete operand snapshots | Open | The previously identified nonempty operands are covered. The new CSR snapshot omits a stored offset of an empty R5 matrix. |
| 8b. Invalid object lifetimes in solve snapshots | Fixed | The report is a separate live object. Only actual double members are used for report overlap. |
| 9. Nondiscriminating recovery overlap | Fixed | Exact and partial overlap with \(b\) now use disjoint interface storage. The interface-overlap case remains separate. |
| 10. NaN comparisons and transpose equality | Fixed | The previous corrections remain intact. |
| 11. Allocation before impossible coverage refusal | Fixed | The early coverage bound and \(2^{62}\) regression remain intact. |
| 12. Floating precondition excludes iteration fixture | Fixed | The decision margin admits rounded finite-element matrices. The iteration fixtures receive an independent margin calculation. |
| 13. Unconditional successful-solve claim | Fixed | The claim now conditions the residual guarantee on successful completion and includes Gram-factor failure in Table F. |
| 14. Unconditional moved-from guarantee | Fixed | The documentation qualifies calls requiring the data. The Schwarz and FETI regressions check zero-alpha scaling. |
| 15. Overlapping anchoring thresholds | New | For sufficiently wide sparse rows, both classification predicates hold simultaneously. |
| 16. Floating-fixture verification overclaimed | New | The new checks compare counts without establishing the claimed identities of the floating substructures. |
| 17. Single-condition refusal claim | New | R5 still contains cases violating multiple stated admissibility conditions. |

## Blocking findings

Paths below are relative to `kernels/algebra/decomposition/`. Header references abbreviate `include/imce/kernels/algebra/substructuring.h` to `substructuring.h`. Claim references are to `research/claims/CLM-DD-METHODS.yaml`.

### 1. The decision margin does not establish the documented null-space properties

`substructuring.h:27–44,90–108`, `src/substructuring.cc:237–241,341–344`, `tests/substructuring_test.cc:1125–1150`, claim lines 24–29, 42–46, 108–111.

The revised problem class admits positive definite local matrices classified as floating. The header still asserts three consequences that require an actual constant null space.

The committed three-cycle regression supplies a counterexample. With \(e=2^{-52}\), each local matrix

\[
K_s=\begin{pmatrix}1+e&-1\\-1&1+e\end{pmatrix}
\]

has eigenvalues \(e\) and \(2+e\). Every local matrix is positive definite, the assembled matrix is positive definite, and every local matrix satisfies the floating margin. Nevertheless the columns of \(G\) sum to zero. The regression explicitly expects the resulting singular Gram matrix.

This contradicts the header's assertion at lines 90–94 that \(G^TG\) is nonsingular in the problem class.

Two related assertions fail for the same matrix.

- For the compatible load \((1,-1)^T\), the pinned Neumann solve gives \((1/(1+e),0)^T\). Its second equation evaluates to \(-1/(1+e)\), so the documented exactness for compatible loads does not hold even in exact arithmetic.
- Use this matrix as the sole substructure. Its assembled matrix is positive definite, yet `Factor()` returns `kFloatingIsolated`. The header's assertion that the assembled matrix is then singular is false.

The statement at lines 36–38 that a matrix anchored below \(\tau_{hi}\) is never treated as singular also conflicts with the floating branch below \(\tau_{lo}\).

**Fix:** Distinguish the numerical classification from the actual null-space property throughout the header. Qualify the exactness and nonsingularity arguments by the mathematical hypotheses they require. Document that numerical floating classification can produce `kFloatingIsolated` or a singular Gram matrix even for positive definite assembled inputs. Add a regression for the isolated positive definite example and retain the cycle regression.

### 8a. The empty CSR operand loses its stored offset in the snapshot

`tests/decomposition_test_support.h:70–87,126–143`, `tests/substructuring_test.cc:1050–1054,1253–1255,1285–1302`, claim lines 111–115.

`CsrBits()` immediately returns the shape when `a.rows() == 0`. The empty R5 substructure is constructed through `Sub(Entries{}, {})`, which calls `Csr(0, ...)`. That helper explicitly creates a one-element offset array containing zero and passes it to `MakeCsr()`.

The public CSR contract distinguishes this representation from a default-constructed empty matrix, whose offsets have no elements (`foundation/sparse/include/imce/foundation/sparse/sparse_formats.h:243–250`).

Consequently, a refusal that changes the stored offset of this empty operand would pass the new snapshot comparison. Table R explicitly promises unchanged offsets for every matrix passed.

**Fix:** Snapshot the actual offset view's length and contents, including any stored offset on a zero-row matrix. Snapshot column indices and values using their actual view lengths. Preserve support for default-constructed matrices with no offset storage.

### 15. The floating and anchored regions overlap for admissible sparse matrices

`substructuring.h:27–34`, `src/substructuring.cc:216–241`, `tests/decomposition_test_support.h:145–194`, claim lines 24–28.

The lower threshold is

\[
\tau_{lo}=64m2^{-53}=m2^{-47}.
\]

It reaches \(\tau_{hi}=2^{-26}\) at \(m=2^{21}\). Neither the context nor the public contract restricts the number of stored entries per row below this value.

For a concrete sparse counterexample, take the unit-weight graph Laplacian of a star with \(2^{21}\) leaves and add \(1/16\) to one leaf's diagonal. This is a connected, symmetric positive definite scalar diffusion matrix. The central row has \(2^{21}+1\) entries. All the relevant sums are exactly representable.

\[
r_s=\frac{1/16}{2^{22}}=2^{-26}
=\tau_{hi}<\tau_{lo}.
\]

The claim requires the matrix to be anchored because \(r_s\geq\tau_{hi}\). `AnchoringOf()` returns floating because it evaluates the other predicate first. As a single substructure, it consequently receives `kFloatingIsolated`.

The example requires approximately 6.3 million stored entries, ordinary finite double values, and no intermediate overflow or underflow.

**Fix:** Define disjoint regions for every supported row width. For example, cap the floating bound strictly below the anchored bound, or specify an explicit supported-width restriction with a named refusal. Update the independent reference and add boundary coverage around \(m=2^{21}\), preferably through a directly testable classification helper.

### 16. The fixture checks establish floating counts without establishing floating identities

`tests/decomposition_test_support.h:180–194`, `tests/substructuring_test.cc:185–196,995–998`, `tests/substructuring_iterations_test.cc:80–93`, claim lines 106–108.

The claim says every substructure of every fixture meets the margin and that the floating ones are those found. `ClearlyAnchored()` returns only a count. Both new fixture checks compare that count with the report.

For example, exchanging the results of `Substructuring::floating()` for one anchored and one floating substructure of the 3D iteration fixture leaves the report count unchanged. The solver can continue using its correct internal flags. Neither new check would detect the incorrect public classifications.

The explicit per-index check at `substructuring_test.cc:104–106` covers the nine-substructure fixture only. The new unit fixture loop also omits `FiniteElements<2>(4, 1)`, which the dense-solution test uses.

**Fix:** Produce an independent expected classification for each substructure from its input CSR matrix and compare it with `s.floating(i)` in both fixture loops. Retain the report-count comparison. Include the single-substructure finite-element fixture and specify which deliberately ambiguous or invalid fixtures are excluded from the general margin assertion.

### 17. R5 does not satisfy the revised one-condition-per-call assertion

`tests/substructuring_test.cc:1222–1223,1240–1243`, `src/substructuring.cc:165–185`, claim lines 111–113, 188–193.

Two R5 calls contradict the assertion that each call violates one condition.

- `add(0, ..., Subs(Sub(one, {0})))` supplies global number 0 outside the empty interval \([0,0)\), in addition to the invalid global order.
- `add(1, ..., {})` leaves unknown 0 uncovered and satisfies \(n>\sum_s n_s\), in addition to supplying no substructure.

The checks establish the intended validation precedence through their expected status and message. They cannot establish that every other admissibility condition holds, as the test comment and claim say.

**Fix:** Retain both regressions and describe them explicitly as validation-precedence cases. Restrict the single-condition assertion to conditions that can be isolated. Apply the same qualification to any other structurally inseparable refusal cases.

## Non-blocking observations

- `tests/substructuring_test.cc:369–372` retains the obsolete per-row \(2^{-32}\) rule immediately before the new rule. Lines 1388–1389 still describe the removed report placement.
- `FloatingByRule()` at `tests/substructuring_test.cc:373–395` counts nonzero dense entries when computing \(m\). The public rule counts stored CSR entries, including explicit zeros. The finite-element assembly retains such zeros. The substantial margins make this harmless for the present reference results, but the helper should use the original CSR structure.
- The previous allocation observation concerning `CopyCsr()` remains unchanged.
- `CTX-K-DIRECT` is now declared. The committed changes stay within the node's output and research records. I found no new layer or engine-invariant violation.
- The committed EVD-DD-REVIEW-2 report matches its recorded SHA-256. The claim remains proposed with `evidence: []`. The reported development trials and mutations have no committed passing evidence in this range. Fresh test and integration evidence remains necessary before gluing.
- The default brief command exceeded its 60,000-character limit. Regeneration with `--limit 90000` produced the requested review subject.
- I reviewed the committed range `38818cfd524c..a6fc2b6f8960`, including both commit messages, without building the project or running tests.

VERDICT: return
