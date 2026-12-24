SUBJECT: 3ef8c2352a163e8c74312f0027853842c74d907641bd4f3c45c02783ed2ca473

Reviewer: codex (codex exec --sandbox read-only, reasoning effort medium; it wrote none of the node). Local paths are shortened to <repo> and <home>.

## Findings ledger

| Previous finding | State | Assessment |
|---|---|---|
| 1. Mixed C++/CUDA linkage | Fixed | Separate inline namespaces, declared output views and a mixed-translation-unit parity and refusal test. |
| 2. Normal intermediate overflow | Fixed | The standard normal is formed first, followed by `std::fma`. Both precisions exercise the reported counterexample. |
| 3. Gamma intermediate overflow | Fixed | Mantissa and exponent scaling addresses the reported counterexample. Independent references cover three extreme-scale cases per precision. |
| 4. Chi-square threshold | Fixed | Numerical inversion replaces Wilson–Hilferty, with independent quantile checks and a qualified asymptotic claim. |
| 5. Box–Muller reference | Fixed | Nonzero values of both signs and independent long-double multivariate normal references detect the previous sign error. A new coverage regression is detailed below. |
| 6. Invalid KS samples | Fixed | Nonfinite samples and CDF values are rejected, with regression cases. |
| 7. Sphere marginals | Fixed | The circle's arcsine coordinate and all three sphere coordinates and azimuth are checked. The revised claim introduces a separate statistical mismatch below. |
| 8. Halton accuracy and bases | Fixed | Independent sieve and integer fraction comparisons replace the production bases and additive reference tolerance. |
| 9. Hammersley refusal buffer | Fixed | The wrong-size buffer's sentinel is checked immediately. |
| 10. Fill coverage | Fixed | Every claimed length is enumerated, and all three CPU refusal paths check unchanged storage. |

## New blocking findings

### 11. A1 — The scripted normal test lost its zero-output checks

`foundation/random/tests/distributions_test.cc:208-245` and `research/claims/CLM-RANDOM-ENGINES-DISTRIBUTIONS.yaml:24-26`.

The revised claim explicitly includes positive, negative and zero normal samples. The ordinary scripted distribution has mean 2 and standard deviation 3. Its zero-radius input `(0, 0.5)` therefore produces **2**, and none of its other scripted inputs produces zero. The extreme-scale case produces a positive value.

The previous test checked a standard normal at `(0.5, 0.25)` against zero within four epsilons times the radius and required an exact zero at `(0, 0.5)`. Both assertions were removed. A sampler returning a small nonzero value specifically for a zero-radius standard normal can now escape the scripted checks.

**Fix:** Retain the new signed and extreme examples and restore both previous standard-normal assertions, including the exact zero and original near-zero tolerance.

### 12. A1 — The revised sphere claim attributes KS coverage to moment checks

`research/claims/CLM-RANDOM-ENGINES-DISTRIBUTIONS.yaml:37-40`, `foundation/random/tests/distributions_test.cc:560-572,603-617` and `foundation/random/tests/random_test_support.h:66-72`.

The revised claim introduces the sphere statistics with “in Kolmogorov–Smirnov distance as above”. Only dimensions 2 and 3 use that check. Dimensions 1 and 10 use six-standard-error moment checks.

For example, 50,900 positive signs among 100,000 dimension-1 samples give a discrepancy of 0.009. This passes the implemented six-standard-error limit of approximately 0.009487 but exceeds the claimed DKW threshold of approximately 0.008517. In dimension 10, a constant first-coordinate square of 0.1 passes the moment check despite having a completely different distribution from the sphere marginal.

**Fix:** Explicitly restrict the KS statement to dimensions 2 and 3. Describe the dimension-1 sign frequency and dimension-10 second moment as six-standard-error checks. Alternatively, implement the additional distributional checks if those are intended.

## Non-blocking observations

- `foundation/random/include/imce/foundation/random/distributions.h:403-407` computes `log2(u) / shape_` before clamping. For `shape_ = denorm_min()` and `u = 0.5`, that division itself overflows. The eventual zero is appropriate, but the documentation's unconditional absence of intermediate overflow is too broad. Guard the division or qualify the documentation.
- `foundation/random/include/imce/foundation/random/distributions.h:512-537` now guards the undefined PTRS operations. Its comment says every pair with `v = 0` is redrawn, although the fast acceptance branch still accepts such pairs. The earlier arithmetic hazard is resolved.
- `foundation/random/tests/distributions_test.cc:7-10` still describes every statistical test as having significance about `1e-6`, inconsistent with the corrected six-standard-error description in `random_test_support.h:59-63`.
- The fill documentation now correctly distinguishes pre-launch refusals from failures detected after launch.
- The incremental changes remain within the module and its research records. I found no new layer, dependency or engine-invariant violation. The previous failed review is preserved with a matching report hash.
- Round-two evidence was still underway. Both claims remain proposed, and the available GCC debug log was incomplete. I have not treated pending evidence as a blocking defect or certified outstanding configurations.

I reviewed the committed range `79dad05a81e9..bc8312fc4b43`, its commit message, the generated brief, implementation, tests and records. I performed no build or test run.

VERDICT: return
