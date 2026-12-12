SUBJECT: e6baf6ff4f62cffc3f383e0b4db2813f02ff666c36f0e1c6969e9e08e8bb0f0b

Reviewer: codex (codex exec --sandbox read-only, reasoning effort high; it wrote none of the node). Local paths are shortened to <repo> and <home>.

The committed reference values are correct. I’m returning the node because its checks can also pass an incomplete reference set or a frozen counterexample with an estimate of zero. I reproduced the false passes in memory without modifying any file.

**Blocking findings**

1. **A1/A3 — The frozen estimator can report zero for the counterexample.** Changing the estimator to subtract the two peaks, then regenerating the fixture in memory, produced `difference = estimate = 0` for the designated test case. Every check passed because A1 tests a separate computation and A3 checks only the case ID and split. Check the frozen estimator row itself against the documented `0.484094` difference and `0.903174` fine error, and require its order-one estimate to equal the difference. [reference_a.py:366](benchmarks/references/A/reference_a.py#L366), [reference_a.py:422](benchmarks/references/A/reference_a.py#L422)

2. **A1 — The observation check does not verify the stored time/value pairs.** Reversing the stored `u` vector for ε = 0.01 during generation passed every check after freezing. Omitting ε = 0.01 also passed. The check rebuilds times for whichever epsilons are present, while the file comparison uses the same generator that wrote the values. Require all four documented epsilons and compare each stored rational time, numeric time, and corresponding value against the documented grid and exact formula. [reference_a.py:352](benchmarks/references/A/reference_a.py#L352), [reference_a.py:431](benchmarks/references/A/reference_a.py#L431)

3. **A1 — A non-finite residual passes as small.** At ε = 1, the central difference at `t = 1` evaluates the solution beyond the specified interval. An exact-solution function returning `NaN` outside `[0,1]` passed the entire suite because `abs(NaN) > threshold` is false. Use an in-domain stencil and require a finite residual within tolerance. [reference_a.py:344](benchmarks/references/A/reference_a.py#L344)

4. **A2 — Table coverage and estimator agreement can pass with missing comparisons.** Removing the ε = 0.01 row yielded a passing nine-cell table. Separately, changing an estimator row’s ID and setting its effectivity to zero passed because an unsuccessful ID lookup skips the comparison. Require the documented four epsilons and three step counts, then match the eight coincident frozen endpoint cases by method, ε, step counts, and observation. Require exactly one match per case. [reference_a.py:376](benchmarks/references/A/reference_a.py#L376), [reference_a.py:390](benchmarks/references/A/reference_a.py#L390)

5. **A3 — The request check accepts fewer than 24 requests and missing target coverage.** Removing `A-CAL-02` left 23 requests and no calibration sampled-maximum request for ε = 1. Every check passed. Assert the total and require one request for each expected `(split, ε, target)` combination, alongside the existing tolerance and disjointness checks. [reference_a.py:405](benchmarks/references/A/reference_a.py#L405)

6. **A3 — The ladder and estimator checks accept a smaller search space.** Setting `k_max` to 13 removed `N = 163840` and reduced the estimator set from 336 cases to 312. Both checks passed. Compare the ladder to all 15 specified values and the estimator rows to the full set of method, ε, step-pair, and observation combinations. Verify each row’s split and regime from its step index and ratio. [reference_a.py:414](benchmarks/references/A/reference_a.py#L414), [reference_a.py:419](benchmarks/references/A/reference_a.py#L419)

7. **A3 — The distinguishing pair need not be in test.** Moving `A-TEST-10` and `A-TEST-12` to calibration preserved every passing result. Require both selected requests to belong to test, share ε and the endpoint tolerance, and have the claimed endpoint-only and joint targets. Evaluate the designated backward Euler `N = 10` result against both. [reference_a.py:277](benchmarks/references/A/reference_a.py#L277), [reference_a.py:426](benchmarks/references/A/reference_a.py#L426)

8. **A3 — A conflicting checksum entry is silently discarded.** Prepending an incorrect digest for `cases.json` before its correct entry still passed `A3-sha256sums`. The dictionary assignment overwrites the first digest. Require exactly one entry per pinned file and verify every listed digest. [reference_a.py:438](benchmarks/references/A/reference_a.py#L438)

**Verified and non-blocking.** The script uses only the Python standard library. The three steppers, linear interpolation, and pointwise sampled-maximum metric match the documents. The committed expectations match the cited document values, and the rerun reproduced both counterexample values, all 12 effectivity cells, and the endpoint errors `6.97e-4` and `6.93e-4`. I independently checked all 576 stored time/value pairs, the 24 requests with positive tolerances and disjoint splits, and all 336 estimator case assignments.

Both evidence commands reproduced their pinned result files byte for byte. Repository validation passed. The interface `/sha256` matches the directory digest used by both overlaps. Only the comparisons with the two downstream interfaces remain pending. The committed diff is confined to the declared outputs and this node’s research records.

VERDICT: return
