SUBJECT: 460a631ef234a91d47ec206934fc983630fdcbdc2dd0be5804c394fa748f2369

Reviewer: codex (codex exec --sandbox read-only, reasoning effort medium; it wrote none of the node). Local paths are shortened to <repo> and <home>.

## Findings ledger

| Previous finding | State | Assessment |
|---|---|---|
| 1. Weakly anchored matrices classified as floating | Fixed | The header establishes the null-space precondition and the regression demonstrates the incorrect primal result outside it. The revised claim and fixtures introduce separate issues below. |
| 2. Reachable singular \(G^TG\) | Fixed | The three-cycle regression checks both factories and all three solve variants, including unchanged \(b,x\). |
| 3. Right-hand side overlapping the report | Fixed | Both solves reject the overlap before writing and gather the input before resetting the report. |
| 4. Writable assembled matrix | Fixed | `assembled()` returns an independent copy. The scalar regression checks both solves and the retained coefficient. |
| 5. Asymmetric Schwarz fixture | Fixed | The midpoint calculation is direction-independent, symmetry is checked bitwise, and the RAS documentation is qualified. |
| 6. Dependent dense references | Fixed | `SplitOf()` derives the partition data from the input lists and uses the test’s independent assembly. |
| 7. Indistinguishable FETI preconditioners | Open | The new operator tests distinguish all three implementations, but the solve’s selection of the lumped implementation remains untested. |
| 8. Incomplete unchanged-state checks | Open | Report coverage improved substantially. Several setup operands remain unchecked, and the new solve snapshot accesses storage after the original objects’ lifetimes have ended. |
| 9. Missing or nondiscriminating refusals | Open | The previously identified boundaries are covered. The replacement recovery-overlap case violates two conditions simultaneously. |
| 10. NaN comparisons and transpose equality | Fixed | Matrix comparisons reject nonfinite entries and the transpose comparison checks bit representations. |
| 11. Allocation before impossible coverage refusal | Fixed | The list-length bound precedes allocation, with the \(2^{62}\) regression checking the named refusal. |

## Blocking findings

Paths below are relative to `kernels/algebra/decomposition/`, with public headers under `include/imce/kernels/algebra/`. Claim lines refer to `research/claims/CLM-DD-METHODS.yaml`.

### 7. SolveFeti’s preconditioner selection remains insufficiently tested

`src/substructuring.cc:1368–1369,1391–1395`, `tests/substructuring_test.cc:717–758,769–776,784–810`, `tests/substructuring_iterations_test.cc:94–117,146–151`, claim lines 35–39, 90–94.

Change only the argument passed to `MakeFeti()` inside `SolveFeti()` so that `kLumped` selects `kDirichlet`. The new independent operator tests still pass because they construct their preconditioners through the public factory. The dense solution is unchanged within tolerance, the Dirichlet iteration bounds are stricter than the lumped bounds, and the growth comparison excludes lumped.

The reported mutation exercises the shared implementation branch, leaving this separate selection defect undetected.

**Fix:** Add a discriminating solve-level check, for example independently calculate the first projected PCG step for each kind and compare its reported residual on a fixture where those residuals differ. Alternatively, compare independently established iteration counts that distinguish the variants.

### 8a. Table R still promises more unchanged-state coverage than the tests provide

`tests/partition_test.cc:73–77,166–176,312–348`, `tests/schwarz_test.cc:485–508`, `tests/substructuring_test.cc:1099–1115`, claim lines 102–105.

The GridPartition and CoordinateBisection refusal loops still check only status. The partition tests omit owner snapshots and omit matrix snapshots for the rectangular and 4097-core cases. The rectangular Schwarz refusal checks the report but omits the writable matrix values. The substructure setup loop checks matrix entries but omits the unknown lists.

For example, writing `wide.values()(0) = 0` before returning `kShape` from the rectangular Schwarz case would pass its current checks. The claim explicitly says every vector and matrix is checked after each refusal.

**Fix:** Snapshot and compare every actual operand for each refusal, including the rectangular matrices, separate boundary cases and input lists. Use bitwise comparisons for floating-point inputs containing NaNs or signed zeros.

### 8b. The replacement solve snapshot reads objects whose lifetimes have ended

`tests/substructuring_test.cc:1160–1182,1193–1195`, claim lines 103–105.

Placement construction of `SubstructuringSolveReport` at element 20 reuses storage occupied by several `double` objects. `Bits(buffer_)` subsequently indexes those elements as live doubles and bit-casts them, including the report’s enum fields and padding. Both snapshots do this for every R6 case. This is not a sound C++ object-representation comparison.

**Fix:** Use suitably aligned byte storage and compare its object representation through bytes, with properly constructed objects for the active regions. A simpler alternative is separate live report and vector objects for ordinary cases, plus dedicated order-one overlap cases using an actual `double` member of the report.

### 9. The recovery overlap regression no longer isolates overlap with the right-hand side

`tests/substructuring_test.cc:1344–1347,1355–1364`, `src/substructuring.cc:1272–1284`, claim lines 102–105, 188–190.

The `"recover x over b"` case places \(b\) in `[0,9)`, the interface vector in `[9,14)`, and \(x\) in `[5,14)`. Consequently \(x\) overlaps both inputs. Removing the check for overlap with \(b\) from the recovery path still produces `kInvalidArgument` through the interface-overlap check.

The previous test used \(x=b\) with a separate interface vector. The replacement loses that discriminating coverage.

**Fix:** Restore the exact-alias case and use disjoint interface storage for the partial-overlap case, for example place the interface at `[20,25)`. Retain the individual unchanged-state comparisons.

### 12. The revised floating precondition excludes a claimed iteration fixture

`substructuring.h:34–40`, `tests/decomposition_test_support.h:309–357`, `tests/substructuring_iterations_test.cc:155–166`, claim lines 24–29, 115–118, 137–139.

The new precondition requires a floating matrix to satisfy \(K_s1=0\) in exact arithmetic. The tetrahedral Poisson fixture with \(p=4\), \(H/h=4\) does not meet that requirement for its stored double matrices.

Consider a vertex strictly inside an interior substructure, with mesh spacing \(h=1/16\). Each of its six axial neighbours receives six contributions of \(-1/96\) from the Kuhn tetrahedra. The fixture rounds each contribution to double and accumulates in double. The resulting off-diagonal magnitude is

\[
w=0.06249999999999999=2^{-4}-2^{-57}.
\]

The exact sum of the six magnitudes is \(3/8-3\cdot2^{-56}\), which is not representable as a double. No stored double diagonal can make that row sum exactly zero. The row readily passes the floating tolerance. This uses ordinary in-domain values without overflow or underflow.

The claimed 3D iteration experiment therefore includes floating inputs excluded by the newly documented problem class.

**Fix:** Establish a consistent precondition for rounded discretizations and verify it independently on the fixtures, while preserving the exclusion of genuinely weak anchors. Alternatively, construct the iteration fixtures with exactly representable constant-null-space matrices and explicitly check their row sums before solving.

### 13. The revised claim promises successful solves for an input on which it also promises failure

Claim lines 26–29, 40–47, 96–102, `src/substructuring.cc:861–879,1366–1372`, `tests/substructuring_test.cc:949–976`.

The claim states that a nonsingular \(K_s\) meeting the floating rule is outside the class and that the solves then return OK with a residual norm. Every local matrix of the new three-cycle regression is nonsingular and meets that rule. Its FETI solve returns `kNumerical` without producing \(x\). The regression itself establishes the counterexample.

The header’s wording that such solves *can* return a large residual avoids this unconditional guarantee.

**Fix:** Restrict the successful-solve assertion to the explicit two-substructure regression. State the general residual guarantee conditionally on successful completion, and include the Gram-factor failure among the documented numerical failure paths.

### 14. The new moved-from FETI contract is unconditional, but the base operator bypasses it

`substructuring.h:455–456,503–504`, `tests/substructuring_test.cc:1431–1456`, `kernels/algebra/operator/include/imce/kernels/algebra/linear_operator.h:388–409`, claim lines 105–108.

After moving either FETI object, call `Apply(kNo, 0, x, 0, y)` with valid, disjoint, correctly sized host vectors. `LinearOperator::Apply()` scales \(y\) to zero and returns OK before dispatching to the moved-from check. The documented `kInvalidState` guarantee is false for that call. A zero-order operator also takes the early-success path.

**Fix:** Qualify the moved-from guarantee to cover applications that require the operator data, consistent with the inherited zero-scaling and empty-operation semantics. Add a regression for those semantics alongside the existing nonzero application checks.

## Non-blocking observations

- The committed change is confined to the declared output and node records. I found no new layer violation or parallel speed claim.
- The iteration-test split, 900-second timeouts and balanced-only overlap-two loop already existed at `41c6212a286e`. They were not changed during this incremental round. The existing loop agrees with Table T.
- `substructuring.h:269` promises `kAllocation` when copying fails, although `src/substructuring.cc:99–105` creates throwing temporary vectors inside a `noexcept` function. Consider qualifying that allocation guarantee or using status-returning storage throughout the copy.
- The undeclared `CTX-K-DIRECT` dependency remains outstanding for the lead.
- The previous failed review record matches its committed report digest. The current claim remains proposed with `evidence: []`. The reported development trials and mutations have no committed passing result here. Fresh test and integration evidence remains necessary before gluing.
- The default brief command exceeded its 60,000-character limit. Regeneration with `--limit 90000` produced the requested review subject, independently confirmed by `context subject`.
- I reviewed the committed range `41c6212a286e..38818cfd524c` and its commit messages without building the project or running tests.

VERDICT: return
