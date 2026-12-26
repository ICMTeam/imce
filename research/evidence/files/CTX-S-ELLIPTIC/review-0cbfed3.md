SUBJECT: f5b75ccc39dc9d3375143637b12e1aeacc6b8e460b70d31ead0c687df0b391df

Reviewer: codex (codex exec --sandbox read-only, reasoning effort medium; it wrote none of the node). Local paths are shortened to <repo> and <home>.

## Findings ledger

| Previous finding | State | Assessment |
|---|---|---|
| 1. Results overwritten through aliasing | Fixed | `CheckViews` rejects overlap with the solution object before work. Both regression cases are present. |
| 2. Fine decision population | Fixed | The test checks 27 decisions per QoI, derivative unavailability at every tolerance and decision presence. |
| 3. NaNs discarded by `MaxDifference` | Fixed | Non-finite operands and differences now explicitly fail the comparison. See new finding 8 for a separate regression. |
| 4. Unchanged-result checks | Open | The seeded snapshots omit the result view descriptors. |
| 5. Exact work accounting | Open | All four failure cases now check every counter and callback count. The successful assessment counts still use dependent expected values. |
| 6. Estimator reporting | Fixed | Both regimes report minimum, median and maximum effectivity. Fine false successes and false failures are counted separately. |
| 7. Effective-coefficient tolerance | Fixed | The claim now explicitly states relative agreement. |
| Previous non-blocking observations | Fixed | The scalar qualification, observation-grid comment and applicability predicate are present. |

## Blocking findings

### 4. The snapshots do not establish that every result remains unchanged

`solvers/elliptic/tests/solve_test.cc:448–475,550–568` and `research/claims/CLM-ELLIPTIC-B.yaml:48–53`

`Take` copies the three backing vectors supplied separately by the test. It never captures the actual `solution`, `gradient` and `flux` view descriptors stored in `EllipticSolution`.

**Failing scenario.** A refusal clears `solution.gradient` to a default-constructed view and leaves the original backing vector untouched. Every snapshot comparison passes, although the caller has lost its gradient result view. The same gap applies to post-check failures.

**Fix.** Snapshot and compare each actual result view's data pointer, memory space, extents and layout or strides alongside its backing storage. Preserve the existing comparisons of scalar results, evidence and counters.

### 5. Successful assessment counts lack independent expected values

`solvers/elliptic/tests/solve_test.cc:363–368` and `research/claims/CLM-ELLIPTIC-B.yaml:45–46`

The test derives `available` from the returned discretisation assessments and uses that value to check the returned work counters. This establishes consistency between outputs of the solver but does not independently establish the expected split required by the claim and binding rule 2.

**Failing scenario.** On the homogenised work case, a regression changes an available assessment to unavailable and charges it accordingly. Both counter assertions pass. The separate homogenised scheme test at `solve_test.cc:276–284,318–325` conditionally checks available estimates and does not establish the expected availability population either.

**Fix.** Establish the expected availability for each strategy independently, using the documented mesh-doubling predicate on independently assembled observations or analytically justified case expectations. Assert the resulting fixed counts and the corresponding per-QoI availability.

The revised failure-work checks are otherwise sound. In particular, the bad-point case correctly accounts for \(4(64)+10=266\) coefficient evaluations and \(8(63)+8(10)=584\) source evaluations.

### 8. New finding — the fine effectivity check was weakened

`solvers/elliptic/tests/reference_test.cc:119–129,271–275,288–297` and `research/claims/CLM-ELLIPTIC-B.yaml:24–26,54–55`

The previous test checked both effectivity bounds on every individual sample. The revision removes those assertions and checks only the extrema after sorting. There is no finite-value check before sorting.

**Failing scenario.** An interior fine case returns a populated `evidence.total` containing NaN while the observation and decision remain correct. `MaxDifference` sees finite observations, and `has_value()` succeeds. The NaN enters `SpreadOf`, where the floating-point comparison no longer satisfies the ordering requirements of `std::sort`. The extrema can both remain finite and within bounds, allowing the regression to escape detection. Previously the individual effectivity assertions would fail.

The broader new claim that every reference comparison fails on non-finite values also exceeds the checks at `reference_test.cc:203–206,345–357`. Calibration can discard a NaN through `std::fmin`, and positive infinity passes the one-sided lower-bound comparisons for model or total evidence.

**Fix.** Restore the individual fine effectivity assertions, explicitly require finite numerical evidence and finite effectivities before accumulation or sorting, and require finite model bounds and totals before their one-sided reference comparisons. Retain the new distribution reporting.

## Remaining review

The incremental diff `0d2a733..0cbfed3288a6` respects output ownership and layer boundaries. The production aliasing repair is consistent with the documented refusal contract. A1 retains all three comparisons across the four QoIs. The frozen reference digests and previous review report digest match their records.

The previous failed review is recorded correctly. CLM-ELLIPTIC-B remains proposed, with fresh test and integration evidence pending. No build or test was run during this review.

VERDICT: return
