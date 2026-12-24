SUBJECT: 082a4be01d7ad84171fb3218c2f514c0691e613901db1f52e99f90713415c1c6

Reviewer: codex (codex exec --sandbox read-only, reasoning effort medium; it wrote none of the node). Local paths are shortened to <repo> and <home>.

## Findings ledger

| Previous finding | State | Assessment |
|---|---|---|
| 1. Mixed C++/CUDA linkage | Fixed | Separate inline namespaces and mixed-translation-unit parity and refusal tests remain intact. |
| 2. Normal intermediate overflow | Fixed | Standard-normal evaluation followed by `std::fma` and the extreme-scale regression remain intact. |
| 3. Gamma intermediate overflow | Fixed | Mantissa and exponent scaling remains intact. The new guard also prevents overflow in the exponent division. |
| 4. Chi-square threshold | Fixed | Numerical inversion and independent quantile checks remain intact. |
| 5. Box–Muller reference | Fixed | Signed samples and independent long-double references remain intact. |
| 6. Invalid KS samples | Fixed | Nonfinite sample and CDF rejection remains covered. |
| 7. Sphere marginals | Fixed | The circle and three-dimensional sphere marginal checks remain intact. |
| 8. Halton accuracy and bases | Fixed | Independent sieve and integer fraction comparisons remain intact. |
| 9. Hammersley refusal buffer | Fixed | The wrong-size buffer sentinel check remains intact. |
| 10. Fill coverage | Fixed | Enumerated lengths and unchanged-storage refusal checks remain intact. |
| 11. Scripted normal zero-output checks | Fixed | Both original standard-normal assertions and the four-call check are restored for both precisions, retaining the signed and extreme examples. |
| 12. Sphere statistical claim | Fixed | The revised claim limits KS coverage to dimensions 2 and 3 and correctly describes the dimension-1 and dimension-10 moment checks. |

## New blocking findings

None.

## Verification of the incremental changes

- **Finding 11.** `foundation/random/tests/distributions_test.cc:236-247` restores the original scripted words, near-zero tolerance of \(4\epsilon\sqrt{2\ln 2}\), and exact zero assertion. I compared these against the original test at `79dad05`. The expected values are independent of the sampler.
- **Finding 12.** `research/claims/CLM-RANDOM-ENGINES-DISTRIBUTIONS.yaml:38-42` agrees with `foundation/random/tests/distributions_test.cc:569-630`. The sign-frequency bound uses variance \(1/4\), and the dimension-10 squared-coordinate bound uses variance \(0.015\). Both are six-standard-error checks.
- **Gamma correction.** `foundation/random/include/imce/foundation/random/distributions.h:403-417` bounds the exponent before division. The correction is called only for positive shapes below one, so multiplication by the power-of-two threshold is safe. The previously reported `denorm_min()` example now takes the clamp branch.
- **Records.** The committed round-two failure identifies the correct previous subject and commit, supports both claims, and matches the SHA-256 of its preserved report. The run log records the failure consistently.
- **Scope.** The changes are confined to `foundation/random` and the node's research records. No test was weakened. A2 is unchanged. I found no new layer, dependency or engine-invariant violation.

## Non-blocking observations

- `foundation/random/include/imce/foundation/random/distributions.h:415` retains an `exponent < kLowest` conditional that is now redundant after the preceding clamp. It is harmless.
- The PTRS comment and statistical-test header now agree with their implementations.
- Both claims remain proposed. The generated brief reports outstanding test and integration evidence, including an unpinned GCC debug log. This review does not certify those runs or establish readiness for glue.

I reviewed the committed range `bc8312f..49f4713918b5`, its commit message, the generated brief, the relevant implementation and tests, and the evidence records. I performed no build or test run.

VERDICT: accept
